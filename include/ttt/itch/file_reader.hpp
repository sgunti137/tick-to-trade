#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "ttt/itch/messages.hpp"
#include "ttt/itch/wire.hpp"

namespace ttt::itch {

enum class FileEnd : std::uint8_t {
  not_reached,
  end_marker,  // the zero-length message that closes a complete session
  no_marker,   // stopped cleanly between messages, but the session was not closed
  truncated,   // stopped inside a message
};

// Splits a Nasdaq BinaryFILE into messages. Each one is a two-byte big-endian length followed by
// that many bytes, and a length of zero marks the end of the session.
class FileReader {
 public:
  explicit FileReader(std::span<const std::byte> bytes) noexcept : bytes_(bytes) {}

  // The next message without its length, or nothing at the end. See `end()` for why it stopped.
  [[nodiscard]] std::optional<std::span<const std::byte>> next() noexcept {
    if (end_ != FileEnd::not_reached) return std::nullopt;
    const std::size_t left = bytes_.size() - offset_;
    if (left < kPrefix) return stop(left == 0 ? FileEnd::no_marker : FileEnd::truncated);
    const std::size_t length = wire::load<std::uint16_t>(bytes_.data() + offset_);
    if (length == 0) return stop(FileEnd::end_marker);
    if (left - kPrefix < length) return stop(FileEnd::truncated);
    const auto message = bytes_.subspan(offset_ + kPrefix, length);
    offset_ += kPrefix + length;
    last_ = message;
    return message;
  }

  // Whether the file held a whole session. Nasdaq's published files can omit the end marker, so a
  // clean stop straight after the feed's own "end of messages" event also counts.
  [[nodiscard]] bool complete() const noexcept {
    if (end_ == FileEnd::end_marker) return true;
    return end_ == FileEnd::no_marker && last_.size() == SystemEvent::kLength &&
           last_[0] == std::byte{SystemEvent::kType} && last_[11] == std::byte{'C'};
  }

  [[nodiscard]] FileEnd end() const noexcept { return end_; }
  [[nodiscard]] std::size_t offset() const noexcept { return offset_; }

 private:
  static constexpr std::size_t kPrefix = 2;

  std::nullopt_t stop(FileEnd reason) noexcept {
    end_ = reason;
    return std::nullopt;
  }

  std::span<const std::byte> bytes_;
  std::span<const std::byte> last_;
  std::size_t offset_ = 0;
  FileEnd end_ = FileEnd::not_reached;
};

}  // namespace ttt::itch
