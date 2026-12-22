#include "ttt/itch/decoder.hpp"

#include <gtest/gtest.h>

#include <initializer_list>
#include <variant>
#include <vector>

#include "support.hpp"

namespace ttt::itch {
namespace {

struct Recorder {
  using Any = std::variant<SystemEvent, StockDirectory, TradingAction, AddOrder, OrderExecuted,
                           OrderExecutedWithPrice, OrderCancel, OrderDelete, OrderReplace, Trade,
                           CrossTrade, BrokenTrade>;
  std::vector<Any> seen;
  void operator()(const auto& m) { seen.emplace_back(m); }
};

template <class Message>
Message round_trip(const Message& in) {
  Recorder recorder;
  EXPECT_EQ(decode(test::body(in), recorder), DecodeStatus::ok);
  EXPECT_EQ(recorder.seen.size(), 1U);
  return std::get<Message>(recorder.seen.at(0));
}

std::vector<std::byte> bytes(std::initializer_list<int> values) {
  std::vector<std::byte> out;
  for (const int v : values) out.push_back(static_cast<std::byte>(v));
  return out;
}

const Header kHeader{0x1234, 0x5678, 0x1F1A2B3C4D5E};

// Written out by hand from the specification's offsets, so an error shared by the encoder and
// the decoder cannot pass unnoticed.
TEST(Decoder, AddOrderFromLiteralBytes) {
  const auto message = bytes({'A',                                             // type
                              0x00, 0x0D,                                      // locate 13
                              0x00, 0x02,                                      // tracking 2
                              0x1F, 0x1A, 0xCE, 0xD8, 0xB8, 0x00,              // timestamp
                              0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03,  // reference
                              'S',                                             // side
                              0x00, 0x00, 0x01, 0x2C,                          // 300 shares
                              'A',  'A',  'P',  'L',  ' ',  ' ',  ' ',  ' ',   // symbol
                              0x00, 0x12, 0xD6, 0x44});                        // $123.45
  Recorder recorder;
  ASSERT_EQ(decode(message, recorder), DecodeStatus::ok);
  const auto& m = std::get<AddOrder>(recorder.seen.at(0));
  EXPECT_EQ(m.header.locate, 13);
  EXPECT_EQ(m.header.tracking, 2);
  EXPECT_EQ(m.header.timestamp_ns, 0x1F1ACED8B800U);
  EXPECT_EQ(m.ref, 0x010203U);
  EXPECT_EQ(m.side, Side::sell);
  EXPECT_EQ(m.shares, 300U);
  EXPECT_EQ(m.symbol.view(), "AAPL");
  EXPECT_EQ(m.price.raw, 1'234'500U);
}

TEST(Decoder, ReplaceFromLiteralBytes) {
  const auto message = bytes({'U', 0, 1, 0, 0, 0, 0, 0, 0, 0, 9,  // header
                              0,   0, 0, 0, 0, 0, 0, 5,           // original
                              0,   0, 0, 0, 0, 0, 0, 6,           // new
                              0,   0, 0, 7,                       // shares
                              0,   0, 0, 8});                     // price
  Recorder recorder;
  ASSERT_EQ(decode(message, recorder), DecodeStatus::ok);
  const auto& m = std::get<OrderReplace>(recorder.seen.at(0));
  EXPECT_EQ(m.header.timestamp_ns, 9U);
  EXPECT_EQ(m.original_ref, 5U);
  EXPECT_EQ(m.new_ref, 6U);
  EXPECT_EQ(m.shares, 7U);
  EXPECT_EQ(m.price.raw, 8U);
}

TEST(Decoder, AttributedAddCarriesTheSameFields) {
  Buffer message = test::body(AddOrder{kHeader, 42, Side::buy, 100, test::symbol("MSFT"), {500}});
  message[0] = std::byte{'F'};
  for (const char c : {'G', 'S', 'C', 'O'}) message.push_back(static_cast<std::byte>(c));
  Recorder recorder;
  ASSERT_EQ(decode(message, recorder), DecodeStatus::ok);
  EXPECT_EQ(std::get<AddOrder>(recorder.seen.at(0)).ref, 42U);
}

TEST(Decoder, RoundTripsEveryMessage) {
  EXPECT_EQ(round_trip(SystemEvent{kHeader, 'Q'}).event, 'Q');
  EXPECT_EQ(round_trip(StockDirectory{kHeader, test::symbol("BRK.A"), 1}).round_lot, 1U);
  EXPECT_EQ(round_trip(TradingAction{kHeader, test::symbol("X"), 'H'}).state, 'H');

  const auto executed = round_trip(OrderExecuted{kHeader, 1, 2, 3});
  EXPECT_EQ(executed.header.timestamp_ns, kHeader.timestamp_ns);
  EXPECT_EQ(executed.shares, 2U);
  EXPECT_EQ(executed.match, 3U);

  const auto priced = round_trip(OrderExecutedWithPrice{kHeader, 1, 2, 3, false, {4}});
  EXPECT_FALSE(priced.printable);
  EXPECT_EQ(priced.price.raw, 4U);

  EXPECT_EQ(round_trip(OrderCancel{kHeader, 1, 2}).shares, 2U);
  EXPECT_EQ(round_trip(OrderDelete{kHeader, ~OrderRef{0}}).ref, ~OrderRef{0});

  const auto trade = round_trip(Trade{kHeader, 0, Side::buy, 5, test::symbol("A"), {6}, 7});
  EXPECT_EQ(trade.price.raw, 6U);
  EXPECT_EQ(trade.match, 7U);

  const auto cross = round_trip(CrossTrade{kHeader, 1ULL << 40, test::symbol("B"), {8}, 9, 'O'});
  EXPECT_EQ(cross.shares, 1ULL << 40);
  EXPECT_EQ(cross.price.raw, 8U);
  EXPECT_EQ(cross.cross_type, 'O');

  EXPECT_EQ(round_trip(BrokenTrade{kHeader, 10}).match, 10U);
}

TEST(Decoder, RejectsEveryWrongLengthForEveryType) {
  for (int type = 0; type < 256; ++type) {
    const std::size_t right = message_length(static_cast<char>(type));
    for (std::size_t length = 1; length <= 64; ++length) {
      // An exact-size heap buffer, so address sanitizer sees any read past the end.
      std::vector<std::byte> message(length, std::byte{'S'});
      message[0] = static_cast<std::byte>(type);
      Recorder recorder;
      const DecodeStatus status = decode(message, recorder);
      if (right == 0) {
        EXPECT_EQ(status, DecodeStatus::unknown_type);
      } else if (length != right) {
        EXPECT_EQ(status, DecodeStatus::bad_length);
      }
      EXPECT_EQ(recorder.seen.size(), status == DecodeStatus::ok ? 1U : 0U);
    }
  }
}

TEST(Decoder, RejectsEmptyAndInvalidFields) {
  Recorder recorder;
  EXPECT_EQ(decode({}, recorder), DecodeStatus::bad_length);

  Buffer add = test::body(AddOrder{kHeader, 1, Side::buy, 1, test::symbol("A"), {1}});
  add[19] = std::byte{'b'};
  EXPECT_EQ(decode(add, recorder), DecodeStatus::bad_field);

  Buffer priced = test::body(OrderExecutedWithPrice{kHeader, 1, 2, 3, true, {4}});
  priced[31] = std::byte{'?'};
  EXPECT_EQ(decode(priced, recorder), DecodeStatus::bad_field);
  EXPECT_TRUE(recorder.seen.empty());
}

TEST(Decoder, SkipsValidMessagesThatDoNotAffectTheBook) {
  std::vector<std::byte> message(50, std::byte{' '});
  message[0] = std::byte{'I'};
  Recorder recorder;
  EXPECT_EQ(decode(message, recorder), DecodeStatus::skipped);
  EXPECT_FALSE(is_error(DecodeStatus::skipped));
  EXPECT_TRUE(recorder.seen.empty());
}

}  // namespace
}  // namespace ttt::itch
