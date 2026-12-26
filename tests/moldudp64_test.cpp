#include "ttt/net/moldudp64.hpp"

#include <gtest/gtest.h>

#include <vector>

namespace ttt::net {
namespace {

constexpr Session kSession{'S', 'E', 'S', 'S', 'I', 'O', 'N', '0', '0', '1'};
using Bytes = std::vector<std::byte>;

Bytes copy(std::span<const std::byte> s) { return {s.begin(), s.end()}; }

TEST(MoldUdp64, ParsesLiteralBytes) {
  const Bytes packet = [] {
    Bytes b;
    for (const char c : kSession) b.push_back(static_cast<std::byte>(c));
    for (const int v : {0, 0, 0, 0, 0, 0, 1, 2,  // sequence 258
                        0, 2,                    // two messages
                        0, 1, 0x78, 0, 2, 0x79, 0x7A}) {
      b.push_back(static_cast<std::byte>(v));
    }
    return b;
  }();
  const auto parsed = MoldPacket::parse(packet);
  ASSERT_TRUE(parsed);
  EXPECT_EQ(parsed->session(), kSession);
  EXPECT_EQ(parsed->sequence(), 258U);
  std::vector<std::pair<std::uint64_t, std::size_t>> seen;
  parsed->for_each([&](std::uint64_t n, auto m) { seen.emplace_back(n, m.size()); });
  EXPECT_EQ(seen, (std::vector<std::pair<std::uint64_t, std::size_t>>{{258, 1}, {259, 2}}));
}

TEST(MoldUdp64, RejectsEveryTruncationAndTrailingBytes) {
  MoldPacker packer(kSession);
  ASSERT_TRUE(packer.add(Bytes(3)));
  ASSERT_TRUE(packer.add(Bytes(5)));
  Bytes whole = copy(packer.packet());
  for (std::size_t size = 0; size < whole.size(); ++size) {
    // An exact-size buffer, so address sanitizer sees any read past the end.
    EXPECT_FALSE(
        MoldPacket::parse(Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size))));
  }
  EXPECT_TRUE(MoldPacket::parse(whole));
  whole.push_back(std::byte{0});
  EXPECT_FALSE(MoldPacket::parse(whole));
}

TEST(MoldUdp64, PackerSplitsAMessageStreamWithoutLosingAny) {
  MoldPacker packer(kSession, 100);
  std::vector<Bytes> packets;
  const auto flush = [&] {
    packets.push_back(copy(packer.packet()));
    packer.next();
  };
  for (int i = 0; i < 500; ++i) {
    const Bytes message(static_cast<std::size_t>(12 + i % 39), static_cast<std::byte>(i));
    if (!packer.add(message)) {
      flush();
      ASSERT_TRUE(packer.add(message));
    }
  }
  flush();

  std::uint64_t expected = 100;
  for (const Bytes& bytes : packets) {
    EXPECT_LE(bytes.size(), kMaxPacket);
    const auto packet = MoldPacket::parse(bytes);
    ASSERT_TRUE(packet);
    packet->for_each([&](std::uint64_t sequence, auto message) {
      EXPECT_EQ(sequence, expected);
      const auto i = expected - 100;
      EXPECT_EQ(message.size(), 12 + i % 39);
      EXPECT_EQ(message[0], static_cast<std::byte>(i));
      ++expected;
    });
  }
  EXPECT_EQ(expected, 600U);
  EXPECT_EQ(packer.next_sequence(), 600U);
}

TEST(MoldUdp64, HeartbeatAndEndOfSessionCarryTheNextSequence) {
  MoldPacker packer(kSession, 7);
  const auto heartbeat = MoldPacket::parse(packer.packet());
  ASSERT_TRUE(heartbeat);
  EXPECT_TRUE(heartbeat->heartbeat());
  EXPECT_EQ(heartbeat->sequence(), 7U);

  const auto end = MoldPacket::parse(packer.end_of_session());
  ASSERT_TRUE(end);
  EXPECT_TRUE(end->end_of_session());
  EXPECT_FALSE(end->heartbeat());
  EXPECT_EQ(end->count(), 0U);
  EXPECT_EQ(end->sequence(), 7U);
}

TEST(MoldUdp64, RefusesAMessageThatCanNeverFit) {
  MoldPacker packer(kSession);
  EXPECT_THROW(packer.add(Bytes(kMaxPacket)), std::length_error);
}

}  // namespace
}  // namespace ttt::net
