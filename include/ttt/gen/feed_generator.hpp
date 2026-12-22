#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "ttt/itch/encoder.hpp"
#include "ttt/itch/messages.hpp"

namespace ttt::gen {

struct FeedConfig {
  std::uint64_t seed = 1;
  std::uint64_t messages = 1'000'000;  // order messages, not counting the opening and closing ones
  std::uint16_t symbols = 8;
};

// Produces a small, valid ITCH trading day: books never cross, and executions hit the oldest
// order at the best price. The same config gives the same bytes on every platform.
//
// It finds the best price by scanning its own list of orders and does not use the project's
// book, so a bug in the book cannot hide itself in the test data.
class FeedGenerator {
 public:
  explicit FeedGenerator(const FeedConfig& config) : config_(config), random_(config.seed) {
    for (std::uint16_t i = 0; i < std::max<std::uint16_t>(config.symbols, 1); ++i) {
      Stock stock;
      std::string name = "TST" + std::to_string(i);
      name.resize(stock.symbol.chars.size(), ' ');
      std::copy(name.begin(), name.end(), stock.symbol.chars.begin());
      stock.locate = static_cast<itch::StockLocate>(i + 1);
      stock.middle_tick = 2'000 + below(20'000);
      stocks_.push_back(std::move(stock));
    }
  }

  // Appends the whole session. `flush(buffer)` is called whenever the buffer grows large and may
  // write it out and clear it, so long feeds need little memory.
  void run(itch::Buffer& out, auto&& flush) {
    using namespace itch;
    time_ns_ = 3 * kHour;
    append(out, SystemEvent{header(0), 'O'});
    for (const Stock& s : stocks_) {
      append(out, StockDirectory{header(s.locate), s.symbol, 100});
      append(out, TradingAction{header(s.locate), s.symbol, 'T'});
    }
    append(out, SystemEvent{header(0), 'S'});
    time_ns_ = 9 * kHour + kHour / 2;
    append(out, SystemEvent{header(0), 'Q'});
    // Spread the messages over the 6.5 hours of market hours.
    max_step_ns_ = 13 * kHour / std::max<std::uint64_t>(config_.messages, 1);
    for (std::uint64_t i = 0; i < config_.messages; ++i) {
      step(out, stocks_[below(static_cast<std::uint32_t>(stocks_.size()))]);
      if (out.size() >= kFlushBytes) flush(out);
    }
    time_ns_ = std::max(time_ns_, 16 * kHour);
    append(out, SystemEvent{header(0), 'M'});
    append(out, SystemEvent{header(0), 'E'});
    append(out, SystemEvent{header(0), 'C'});
    append_end_marker(out);
    flush(out);
  }

  void run(itch::Buffer& out) {
    run(out, [](itch::Buffer&) {});
  }

 private:
  static constexpr std::uint64_t kHour = 3'600'000'000'000;
  static constexpr std::size_t kFlushBytes = std::size_t{1} << 20;
  static constexpr std::size_t kMaxOrders = 200;  // per stock
  static constexpr std::uint32_t kTick = 100;     // one cent
  static constexpr std::uint32_t kMinimumTick = 200;

  struct LiveOrder {
    itch::OrderRef ref = 0;  // references only increase, so a lower one is older
    itch::Side side = itch::Side::buy;
    std::uint32_t tick = 0;
    itch::Shares shares = 0;
  };

  struct Stock {
    itch::Symbol symbol;
    itch::StockLocate locate = 0;
    std::uint32_t middle_tick = 0;
    std::vector<LiveOrder> orders;
  };

  // std::uniform_int_distribution may differ between standard libraries, which would break
  // reproducibility. The slight bias of a modulus does not matter here.
  std::uint32_t below(std::uint32_t limit) { return static_cast<std::uint32_t>(random_() % limit); }

  itch::Header header(itch::StockLocate locate) {
    if (max_step_ns_ > 0) time_ns_ += random_() % max_step_ns_;
    return {locate, 0, time_ns_};
  }

  static const LiveOrder* best(const Stock& s, itch::Side side) {
    const LiveOrder* found = nullptr;
    for (const LiveOrder& o : s.orders) {
      if (o.side != side) continue;
      const bool better = found == nullptr ||
                          (side == itch::Side::buy ? o.tick > found->tick : o.tick < found->tick) ||
                          (o.tick == found->tick && o.ref < found->ref);
      if (better) found = &o;
    }
    return found;
  }

  // A price near the middle that does not reach the other side of the book.
  std::uint32_t passive_tick(const Stock& s, itch::Side side) {
    const std::uint32_t distance = 1 + std::min(below(30), below(30));
    if (side == itch::Side::buy) {
      const LiveOrder* ask = best(s, itch::Side::sell);
      const std::uint32_t tick = s.middle_tick - distance;
      return ask != nullptr ? std::min(tick, ask->tick - 1) : tick;
    }
    const LiveOrder* bid = best(s, itch::Side::buy);
    const std::uint32_t tick = s.middle_tick + distance;
    return bid != nullptr ? std::max(tick, bid->tick + 1) : tick;
  }

  itch::Shares quantity() { return below(4) == 0 ? 1 + below(99) : 100 * (1 + below(10)); }

  void step(itch::Buffer& out, Stock& s) {
    using namespace itch;
    if (below(50) == 0) {  // drift
      s.middle_tick = std::max(kMinimumTick, s.middle_tick + below(3) - 1);
    }
    const std::uint32_t roll = below(100);
    if (s.orders.size() < 10 || (roll < 46 && s.orders.size() < kMaxOrders)) {
      const Side side = below(2) == 0 ? Side::buy : Side::sell;
      const LiveOrder order{next_ref_++, side, passive_tick(s, side), quantity()};
      append(out, AddOrder{header(s.locate), order.ref, side, order.shares, s.symbol,
                           Price{order.tick * kTick}});
      s.orders.push_back(order);
      return;
    }
    if (roll < 56) {
      execute(out, s);
      return;
    }
    const std::size_t index = below(static_cast<std::uint32_t>(s.orders.size()));
    LiveOrder& order = s.orders[index];
    if (roll < 62 && order.shares > 1) {
      const Shares removed = 1 + below(order.shares - 1);
      append(out, OrderCancel{header(s.locate), order.ref, removed});
      order.shares -= removed;
    } else if (roll < 74) {
      const OrderRef original = order.ref;
      const Side side = order.side;
      erase(s, index);
      const LiveOrder moved{next_ref_++, side, passive_tick(s, side), quantity()};
      append(out, OrderReplace{header(s.locate), original, moved.ref, moved.shares,
                               Price{moved.tick * kTick}});
      s.orders.push_back(moved);
    } else {
      append(out, OrderDelete{header(s.locate), order.ref});
      erase(s, index);
    }
  }

  void execute(itch::Buffer& out, Stock& s) {
    using namespace itch;
    const Side side = below(2) == 0 ? Side::buy : Side::sell;
    const LiveOrder* target = best(s, side);
    if (target == nullptr) target = best(s, side == Side::buy ? Side::sell : Side::buy);
    const auto index = static_cast<std::size_t>(target - s.orders.data());
    LiveOrder& order = s.orders[index];
    const Shares shares = below(2) == 0 ? order.shares : 1 + below(order.shares);
    const std::uint32_t kind = below(10);
    if (kind == 0) {  // price improvement of a tenth of a cent
      append(out, OrderExecutedWithPrice{header(s.locate), order.ref, shares, next_match_++, true,
                                         Price{order.tick * kTick + 10}});
    } else if (kind == 1) {  // a hidden order trades, and the displayed book stays the same
      append(out, Trade{header(s.locate), 0, Side::buy, shares, s.symbol, Price{order.tick * kTick},
                        next_match_++});
      return;
    } else {
      append(out, OrderExecuted{header(s.locate), order.ref, shares, next_match_++});
    }
    order.shares -= shares;
    if (order.shares == 0) erase(s, index);
  }

  static void erase(Stock& s, std::size_t index) {
    s.orders[index] = s.orders.back();
    s.orders.pop_back();
  }

  FeedConfig config_;
  std::mt19937_64 random_;
  std::vector<Stock> stocks_;
  itch::OrderRef next_ref_ = 1;
  std::uint64_t next_match_ = 1;
  std::uint64_t time_ns_ = 0;
  std::uint64_t max_step_ns_ = 0;
};

}  // namespace ttt::gen
