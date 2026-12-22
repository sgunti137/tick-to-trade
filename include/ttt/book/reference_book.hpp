#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>

#include "ttt/itch/messages.hpp"

namespace ttt::book {

using itch::OrderRef;
using itch::Price;
using itch::Shares;
using itch::Side;

enum class BookResult : std::uint8_t {
  ok,
  unknown_order,    // refers to an order that is not on the book
  duplicate_order,  // adds an order reference that is already on the book
  zero_shares,      // adds or removes nothing
  too_many_shares,  // removes more than the order has left
};
inline constexpr std::size_t kBookResults = 5;

struct Order {
  Side side = Side::buy;
  Price price;
  Shares shares = 0;
};

struct Level {
  std::uint64_t shares = 0;
  std::uint32_t orders = 0;
  friend bool operator==(const Level&, const Level&) = default;
};

struct Quote {
  Price price;
  std::uint64_t shares = 0;
  friend bool operator==(const Quote&, const Quote&) = default;
};

struct BestQuotes {
  std::optional<Quote> bid;
  std::optional<Quote> ask;

  [[nodiscard]] bool locked() const noexcept { return bid && ask && bid->price == ask->price; }
  [[nodiscard]] bool crossed() const noexcept { return bid && ask && bid->price > ask->price; }
  friend bool operator==(const BestQuotes&, const BestQuotes&) = default;
};

// The displayed book for one security, written to be obviously correct and not fast. It stays in
// the project as the baseline to measure against and the answer key for the optimized book.
//
// Every operation either applies in full or returns an error and leaves the book unchanged.
class ReferenceBook {
 public:
  using Bids = std::map<Price, Level, std::greater<>>;  // best (highest) first
  using Asks = std::map<Price, Level>;                  // best (lowest) first

  BookResult add(OrderRef ref, Side side, Price price, Shares shares) {
    if (shares == 0) return BookResult::zero_shares;
    if (!orders_.try_emplace(ref, Order{side, price, shares}).second) {
      return BookResult::duplicate_order;
    }
    with_levels(side, [&](auto& levels) {
      Level& level = levels[price];
      level.shares += shares;
      ++level.orders;
    });
    return BookResult::ok;
  }

  // Removes some or all of an order: used for both executions and partial cancels.
  BookResult reduce(OrderRef ref, Shares shares) {
    const auto it = orders_.find(ref);
    if (it == orders_.end()) return BookResult::unknown_order;
    if (shares == 0) return BookResult::zero_shares;
    if (shares > it->second.shares) return BookResult::too_many_shares;
    if (shares == it->second.shares) {
      erase(it);
    } else {
      it->second.shares -= shares;
      with_levels(it->second.side,
                  [&](auto& levels) { levels.at(it->second.price).shares -= shares; });
    }
    return BookResult::ok;
  }

  BookResult remove(OrderRef ref) {
    const auto it = orders_.find(ref);
    if (it == orders_.end()) return BookResult::unknown_order;
    erase(it);
    return BookResult::ok;
  }

  BookResult replace(OrderRef original, OrderRef replacement, Price price, Shares shares) {
    const auto it = orders_.find(original);
    if (it == orders_.end()) return BookResult::unknown_order;
    if (shares == 0) return BookResult::zero_shares;
    if (orders_.contains(replacement)) return BookResult::duplicate_order;
    const Side side = it->second.side;
    erase(it);
    return add(replacement, side, price, shares);
  }

  [[nodiscard]] const Order* find(OrderRef ref) const {
    const auto it = orders_.find(ref);
    return it == orders_.end() ? nullptr : &it->second;
  }

  [[nodiscard]] BestQuotes best() const {
    BestQuotes quotes;
    if (!bids_.empty()) quotes.bid = Quote{bids_.begin()->first, bids_.begin()->second.shares};
    if (!asks_.empty()) quotes.ask = Quote{asks_.begin()->first, asks_.begin()->second.shares};
    return quotes;
  }

  [[nodiscard]] const Bids& bids() const noexcept { return bids_; }
  [[nodiscard]] const Asks& asks() const noexcept { return asks_; }
  [[nodiscard]] std::size_t order_count() const noexcept { return orders_.size(); }

  // Rebuilds every price level from the individual orders and compares. Linear in the number of
  // orders, so callers run it periodically and not after each message.
  [[nodiscard]] bool levels_match_orders() const {
    Bids bids;
    Asks asks;
    for (const auto& [ref, order] : orders_) {
      Level& level = order.side == Side::buy ? bids[order.price] : asks[order.price];
      level.shares += order.shares;
      ++level.orders;
    }
    return bids == bids_ && asks == asks_;
  }

 private:
  using Orders = std::unordered_map<OrderRef, Order>;

  template <class F>
  void with_levels(Side side, F&& f) {
    if (side == Side::buy) {
      f(bids_);
    } else {
      f(asks_);
    }
  }

  void erase(Orders::iterator it) {
    const Order order = it->second;
    with_levels(order.side, [&](auto& levels) {
      const auto level = levels.find(order.price);
      level->second.shares -= order.shares;
      if (--level->second.orders == 0) levels.erase(level);
    });
    orders_.erase(it);
  }

  Orders orders_;
  Bids bids_;
  Asks asks_;
};

}  // namespace ttt::book
