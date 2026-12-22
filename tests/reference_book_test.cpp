#include "ttt/book/reference_book.hpp"

#include <gtest/gtest.h>

namespace ttt::book {
namespace {

using enum BookResult;
constexpr auto kBuy = Side::buy;
constexpr auto kSell = Side::sell;

TEST(ReferenceBook, StartsEmpty) {
  const ReferenceBook book;
  EXPECT_EQ(book.best(), BestQuotes{});
  EXPECT_EQ(book.order_count(), 0U);
}

TEST(ReferenceBook, BestIsHighestBidAndLowestAskWithLevelTotals) {
  ReferenceBook book;
  EXPECT_EQ(book.add(1, kBuy, {100}, 10), ok);
  EXPECT_EQ(book.add(2, kBuy, {102}, 20), ok);
  EXPECT_EQ(book.add(3, kBuy, {102}, 5), ok);
  EXPECT_EQ(book.add(4, kSell, {105}, 7), ok);
  EXPECT_EQ(book.add(5, kSell, {104}, 9), ok);
  EXPECT_EQ(book.best().bid, (Quote{{102}, 25}));
  EXPECT_EQ(book.best().ask, (Quote{{104}, 9}));
  EXPECT_EQ(book.bids().at({102}), (Level{25, 2}));
}

TEST(ReferenceBook, PartialThenFullReductionRemovesTheLevel) {
  ReferenceBook book;
  EXPECT_EQ(book.add(1, kSell, {100}, 10), ok);
  EXPECT_EQ(book.reduce(1, 4), ok);
  EXPECT_EQ(book.best().ask, (Quote{{100}, 6}));
  EXPECT_EQ(book.reduce(1, 6), ok);
  EXPECT_TRUE(book.asks().empty());
  EXPECT_EQ(book.reduce(1, 1), unknown_order);
}

TEST(ReferenceBook, ReplaceKeepsTheSide) {
  ReferenceBook book;
  EXPECT_EQ(book.add(1, kSell, {100}, 10), ok);
  EXPECT_EQ(book.replace(1, 2, {99}, 30), ok);
  EXPECT_EQ(book.find(1), nullptr);
  EXPECT_EQ(book.best().ask, (Quote{{99}, 30}));
  EXPECT_FALSE(book.best().bid);
}

TEST(ReferenceBook, ErrorsLeaveTheBookUnchanged) {
  ReferenceBook book;
  EXPECT_EQ(book.add(1, kBuy, {100}, 10), ok);
  EXPECT_EQ(book.add(2, kBuy, {90}, 10), ok);
  const auto bids = book.bids();

  EXPECT_EQ(book.add(1, kSell, {101}, 5), duplicate_order);
  EXPECT_EQ(book.add(3, kSell, {101}, 0), zero_shares);
  EXPECT_EQ(book.reduce(9, 1), unknown_order);
  EXPECT_EQ(book.reduce(1, 0), zero_shares);
  EXPECT_EQ(book.reduce(1, 11), too_many_shares);
  EXPECT_EQ(book.remove(9), unknown_order);
  EXPECT_EQ(book.replace(9, 10, {1}, 1), unknown_order);
  EXPECT_EQ(book.replace(1, 2, {1}, 1), duplicate_order);
  EXPECT_EQ(book.replace(1, 3, {1}, 0), zero_shares);

  EXPECT_EQ(book.bids(), bids);
  EXPECT_TRUE(book.asks().empty());
  EXPECT_EQ(book.order_count(), 2U);
  EXPECT_TRUE(book.levels_match_orders());
}

TEST(ReferenceBook, LevelTotalsCanExceed32Bits) {
  ReferenceBook book;
  EXPECT_EQ(book.add(1, kBuy, {1}, ~Shares{0}), ok);
  EXPECT_EQ(book.add(2, kBuy, {1}, ~Shares{0}), ok);
  EXPECT_EQ(book.best().bid->shares, 2 * std::uint64_t{~Shares{0}});
}

TEST(BestQuotes, LockedAndCrossed) {
  ReferenceBook book;
  EXPECT_EQ(book.add(1, kBuy, {100}, 1), ok);
  EXPECT_FALSE(book.best().locked() || book.best().crossed());
  EXPECT_EQ(book.add(2, kSell, {100}, 1), ok);
  EXPECT_TRUE(book.best().locked());
  EXPECT_FALSE(book.best().crossed());
  EXPECT_EQ(book.add(3, kSell, {99}, 1), ok);
  EXPECT_TRUE(book.best().crossed());
}

}  // namespace
}  // namespace ttt::book
