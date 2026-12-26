#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>

#include "ttt/itch/wire.hpp"

// MoldUDP64, the packet format Nasdaq uses to multicast ITCH.
// https://m.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/moldudp64.pdf
namespace ttt::net {

using Session = std::array<char, 10>;

inline constexpr std::size_t kMoldHeader = 20;
inline constexpr std::uint16_t kEndOfSession = 0xFFFF;
// Fits one Ethernet frame after the IP and UDP headers, so packets are never fragmented.
inline constexpr std::size_t kMaxPacket = 1472;

// A view of one received packet. Only `parse` makes one, and it checks every length first, so
// walking the messages needs no further checks.
class MoldPacket {
 public:
  [[nodiscard]] static std::optional<MoldPacket> parse(std::span<const std::byte> bytes) noexcept {
    if (bytes.size() < kMoldHeader) return std::nullopt;
    MoldPacket packet;
    std::memcpy(packet.session_.data(), bytes.data(), packet.session_.size());
    packet.sequence_ = itch::wire::load<std::uint64_t>(bytes.data() + 10);
    const auto count = itch::wire::load<std::uint16_t>(bytes.data() + 18);
    packet.end_of_session_ = count == kEndOfSession;
    packet.count_ = packet.end_of_session_ ? std::uint16_t{0} : count;
    packet.blocks_ = bytes.subspan(kMoldHeader);

    std::size_t offset = 0;
    for (std::uint16_t i = 0; i < packet.count_; ++i) {
      if (packet.blocks_.size() - offset < 2) return std::nullopt;
      const std::size_t length = itch::wire::load<std::uint16_t>(packet.blocks_.data() + offset);
      offset += 2;
      if (packet.blocks_.size() - offset < length) return std::nullopt;
      offset += length;
    }
    if (offset != packet.blocks_.size()) return std::nullopt;
    return packet;
  }

  [[nodiscard]] const Session& session() const noexcept { return session_; }
  // Number of the first message. A heartbeat or end of session carries the next one expected.
  [[nodiscard]] std::uint64_t sequence() const noexcept { return sequence_; }
  [[nodiscard]] std::uint16_t count() const noexcept { return count_; }
  [[nodiscard]] bool heartbeat() const noexcept { return count_ == 0 && !end_of_session_; }
  [[nodiscard]] bool end_of_session() const noexcept { return end_of_session_; }

  // Calls f(sequence, message) for each message in order.
  template <class F>
  void for_each(F&& f) const {
    std::size_t offset = 0;
    for (std::uint16_t i = 0; i < count_; ++i) {
      const std::size_t length = itch::wire::load<std::uint16_t>(blocks_.data() + offset);
      f(sequence_ + i, blocks_.subspan(offset + 2, length));
      offset += 2 + length;
    }
  }

 private:
  MoldPacket() = default;

  Session session_{};
  std::uint64_t sequence_ = 0;
  std::uint16_t count_ = 0;
  bool end_of_session_ = false;
  std::span<const std::byte> blocks_;
};

// Packs messages into packets in a fixed buffer. Add until `add` returns false, send `packet()`,
// call `next()`, and add the refused message again.
class MoldPacker {
 public:
  explicit MoldPacker(const Session& session, std::uint64_t first_sequence = 1) noexcept
      : sequence_(first_sequence) {
    std::memcpy(buffer_.data(), session.data(), session.size());
    write_header(0);
  }

  bool add(std::span<const std::byte> message) {
    if (message.size() > kMaxPacket - kMoldHeader - 2) {
      throw std::length_error("message does not fit in a packet");
    }
    if (size_ + 2 + message.size() > kMaxPacket) return false;
    itch::wire::store(buffer_.data() + size_, static_cast<std::uint16_t>(message.size()));
    std::memcpy(buffer_.data() + size_ + 2, message.data(), message.size());
    size_ += 2 + message.size();
    write_header(++count_);
    return true;
  }

  // With nothing added this is a heartbeat.
  [[nodiscard]] std::span<const std::byte> packet() const noexcept {
    return std::span(buffer_).first(size_);
  }

  void next() noexcept {
    sequence_ += count_;
    count_ = 0;
    size_ = kMoldHeader;
    write_header(0);
  }

  // Closes the session. Call after sending the last messages and `next()`.
  [[nodiscard]] std::span<const std::byte> end_of_session() noexcept {
    write_header(kEndOfSession);
    return std::span(buffer_).first(kMoldHeader);
  }

  [[nodiscard]] std::uint16_t count() const noexcept { return count_; }
  [[nodiscard]] std::uint64_t next_sequence() const noexcept { return sequence_ + count_; }

 private:
  void write_header(std::uint16_t count) noexcept {
    itch::wire::store(buffer_.data() + 10, sequence_);
    itch::wire::store(buffer_.data() + 18, count);
  }

  std::array<std::byte, kMaxPacket> buffer_{};
  std::size_t size_ = kMoldHeader;
  std::uint64_t sequence_;
  std::uint16_t count_ = 0;
};

}  // namespace ttt::net
