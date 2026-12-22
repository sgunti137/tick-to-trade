#include <gtest/gtest.h>

#include "support.hpp"
#include "ttt/check/checker.hpp"

namespace ttt::check {
namespace {

using namespace itch;
constexpr Header kA{1, 0, 0};
constexpr Header kB{2, 0, 0};
const Symbol kSymbolA = test::symbol("AAA");

std::uint64_t count(const Checker<>& c, book::BookResult r) {
  return c.book_results[static_cast<std::size_t>(r)];
}

Checker<> open_market() {
  Checker<> c;
  c(StockDirectory{kA, kSymbolA, 100});
  c(TradingAction{kA, kSymbolA, 'T'});
  c(SystemEvent{{}, 'Q'});
  return c;
}

TEST(Market, KeepsSecuritiesSeparate) {
  book::Market<> market;
  market(AddOrder{kA, 1, Side::buy, 10, kSymbolA, {100}});
  market(AddOrder{kB, 2, Side::buy, 20, test::symbol("BBB"), {200}});
  EXPECT_EQ(market.find(1)->book.best().bid->price.raw, 100U);
  EXPECT_EQ(market.find(2)->book.best().bid->price.raw, 200U);
  EXPECT_EQ(market.find(0), nullptr);
  EXPECT_EQ(market.find(999), nullptr);
  EXPECT_EQ(market.apply(OrderDelete{kB, 1}), book::BookResult::unknown_order);
}

TEST(Market, TradesDoNotMoveTheDisplayedBook) {
  book::Market<> market;
  market(AddOrder{kA, 1, Side::buy, 10, kSymbolA, {100}});
  const auto before = market.find(1)->book.best();
  market(Trade{kA, 0, Side::buy, 10, kSymbolA, {100}, 1});
  market(CrossTrade{kA, 10, kSymbolA, {100}, 2, 'O'});
  market(BrokenTrade{kA, 1});
  EXPECT_EQ(market.find(1)->book.best(), before);
}

TEST(Checker, CountsBookErrorsAndUnknownSymbols) {
  Checker<> c = open_market();
  c(OrderDelete{kA, 77});
  EXPECT_EQ(count(c, book::BookResult::unknown_order), 1U);
  c(AddOrder{kA, 1, Side::buy, 10, test::symbol("ZZZ"), {100}});
  EXPECT_EQ(c.symbol_mismatches, 1U);
  EXPECT_EQ(c.errors(), 2U);
  EXPECT_EQ(c.findings().size(), 2U);
}

TEST(Checker, CountsEachCrossingOnce) {
  Checker<> c = open_market();
  c(AddOrder{kA, 1, Side::buy, 10, kSymbolA, {100}});
  c(AddOrder{kA, 2, Side::sell, 10, kSymbolA, {99}});
  c(AddOrder{kA, 3, Side::sell, 10, kSymbolA, {98}});  // still crossed
  EXPECT_EQ(c.crossed_episodes, 1U);
  c(OrderDelete{kA, 1});
  c(AddOrder{kA, 4, Side::buy, 10, kSymbolA, {98}});
  EXPECT_EQ(c.crossed_episodes, 1U);
  EXPECT_EQ(c.locked_episodes, 1U);
  EXPECT_EQ(c.errors(), 0U);
}

TEST(Checker, IgnoresCrossingWhileHaltedOrOutsideMarketHours) {
  Checker<> c = open_market();
  c(TradingAction{kA, kSymbolA, 'H'});
  c(AddOrder{kA, 1, Side::buy, 10, kSymbolA, {100}});
  c(AddOrder{kA, 2, Side::sell, 10, kSymbolA, {99}});
  EXPECT_EQ(c.crossed_episodes, 0U);
  c(SystemEvent{{}, 'M'});
  c(TradingAction{kA, kSymbolA, 'T'});
  c(AddOrder{kA, 3, Side::sell, 10, kSymbolA, {98}});
  EXPECT_EQ(c.crossed_episodes, 0U);
}

// Sequence seen in real data: trading resumes, then the auction prints, then its fills arrive.
TEST(Checker, AllowsAnOverlapOnlyUntilTheReopeningAuctionClears) {
  Checker<> c = open_market();
  c(TradingAction{kA, kSymbolA, 'P'});
  c(AddOrder{kA, 1, Side::buy, 10, kSymbolA, {102}});
  c(AddOrder{kA, 2, Side::buy, 10, kSymbolA, {101}});
  c(AddOrder{kA, 3, Side::sell, 10, kSymbolA, {100}});
  c(TradingAction{kA, kSymbolA, 'T'});
  EXPECT_EQ(c.reopening_auctions, 1U);
  c(OrderExecuted{kA, 2, 5, 1});  // away from the best bid, but part of the auction
  c(OrderExecutedWithPrice{kA, 1, 10, 2, false, {101}});
  c(OrderExecutedWithPrice{kA, 3, 10, 3, false, {101}});
  EXPECT_EQ(c.crossed_episodes + c.locked_episodes + c.executions_away_from_best, 0U);

  c(AddOrder{kA, 4, Side::sell, 10, kSymbolA, {99}});  // the auction is over, so this counts
  EXPECT_EQ(c.crossed_episodes, 1U);
}

TEST(Checker, FlagsExecutionsAwayFromTheBestPrice) {
  Checker<> c = open_market();
  c(AddOrder{kA, 1, Side::buy, 10, kSymbolA, {100}});
  c(AddOrder{kA, 2, Side::buy, 10, kSymbolA, {101}});
  c(OrderExecuted{kA, 2, 5, 1});
  EXPECT_EQ(c.executions_away_from_best, 0U);
  c(OrderExecuted{kA, 1, 5, 2});
  EXPECT_EQ(c.executions_checked, 2U);
  EXPECT_EQ(c.executions_away_from_best, 1U);
}

}  // namespace
}  // namespace ttt::check
