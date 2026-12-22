#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ttt/book/market.hpp"
#include "ttt/itch/messages.hpp"

namespace ttt::check {

// One thing worth looking at by hand.
struct Finding {
  std::uint64_t timestamp_ns = 0;
  itch::StockLocate locate = 0;
  itch::OrderRef ref = 0;
  std::string what;
};

// Applies messages to a Market and checks the result as it goes.
//
// `book_errors` and `symbol_mismatches` must be zero on valid data: any other value means a bug
// here or a damaged file. The remaining counts can be legitimate, so they are reported with
// examples to explain and do not fail a run.
template <class Book = book::ReferenceBook>
class Checker {
 public:
  void operator()(const itch::AddOrder& m) {
    const auto* security = market_.find(m.header.locate);
    if (security == nullptr || security->symbol != m.symbol) {
      ++symbol_mismatches;
      note(m.header, m.ref, "add order does not match the stock directory");
    }
    apply(m, m.ref);
  }

  void operator()(const itch::OrderExecuted& m) {
    if (const auto* security = market_.find(m.header.locate);
        continuous(security) && !reopening(m.header.locate)) {
      if (const book::Order* order = security->book.find(m.ref)) {
        ++executions_checked;
        const book::BestQuotes best = security->book.best();
        const auto& quote = order->side == itch::Side::buy ? best.bid : best.ask;
        if (quote->price != order->price) {
          ++executions_away_from_best;
          note(m.header, m.ref, "execution away from the best displayed price");
        }
      }
    }
    apply(m, m.ref);
  }

  void operator()(const itch::OrderExecutedWithPrice& m) { apply(m, m.ref); }
  void operator()(const itch::OrderCancel& m) { apply(m, m.ref); }
  void operator()(const itch::OrderDelete& m) { apply(m, m.ref); }
  void operator()(const itch::OrderReplace& m) { apply(m, m.original_ref); }
  void operator()(const itch::TradingAction& m) {
    market_(m);
    // When a halt ends, the feed announces trading before it reports the auction's executions, so
    // the auction's overlapping orders are still on the book. Best-price rules resume once those
    // fills have uncrossed it. A strategy must not trade on the book before then either.
    const auto* security = market_.find(m.header.locate);
    const bool overlapping = overlaps(security->book.best());
    reopening_.resize(std::max(reopening_.size(), std::size_t{m.header.locate} + 1));
    reopening_[m.header.locate] = market_.market_hours() && m.state == 'T' && overlapping;
    if (reopening_[m.header.locate]) ++reopening_auctions;
  }

  void operator()(const auto& m) { market_(m); }  // messages that cannot fail or move a book

  // Compares every book's price levels with its individual orders. Returns the number that differ.
  [[nodiscard]] std::size_t audit() const {
    std::size_t bad = 0;
    market_.for_each([&](const auto& s) { bad += s.book.levels_match_orders() ? 0U : 1U; });
    return bad;
  }

  [[nodiscard]] const book::Market<Book>& market() const noexcept { return market_; }
  [[nodiscard]] const std::vector<Finding>& findings() const noexcept { return findings_; }
  [[nodiscard]] std::uint64_t errors() const noexcept {
    std::uint64_t total = symbol_mismatches;
    for (std::size_t i = 1; i < book_results.size(); ++i) total += book_results[i];
    return total;
  }

  std::array<std::uint64_t, book::kBookResults> book_results{};  // indexed by BookResult
  std::uint64_t symbol_mismatches = 0;
  std::uint64_t executions_checked = 0;
  std::uint64_t executions_away_from_best = 0;
  std::uint64_t crossed_episodes = 0;  // times a book became crossed, not messages while crossed
  std::uint64_t locked_episodes = 0;
  std::uint64_t reopening_auctions = 0;

 private:
  static constexpr std::size_t kMaxFindings = 20;
  enum class Spread : std::uint8_t { normal, locked, crossed };

  // Best-price rules hold only in continuous trading. Outside it, an auction may be collecting
  // orders that overlap on purpose.
  [[nodiscard]] bool continuous(const book::Security<Book>* s) const noexcept {
    return s != nullptr && market_.market_hours() && s->trading_state == 'T';
  }

  void apply(const auto& m, itch::OrderRef ref) {
    const book::BookResult result = market_.apply(m);
    ++book_results[static_cast<std::size_t>(result)];
    if (result != book::BookResult::ok) {
      note(m.header, ref, "book rejected the message");
      return;
    }
    check_spread(m.header, ref);
  }

  [[nodiscard]] static bool overlaps(const book::BestQuotes& best) noexcept {
    return best.crossed() || best.locked();
  }

  [[nodiscard]] bool reopening(itch::StockLocate locate) const {
    return locate < reopening_.size() && reopening_[locate];
  }

  void check_spread(const itch::Header& header, itch::OrderRef ref) {
    const auto* security = market_.find(header.locate);
    if (reopening(header.locate)) {
      if (overlaps(security->book.best())) return;
      reopening_[header.locate] = false;
    }
    Spread now = Spread::normal;
    if (continuous(security)) {
      const book::BestQuotes best = security->book.best();
      if (best.crossed()) now = Spread::crossed;
      if (best.locked()) now = Spread::locked;
    }
    if (header.locate >= spreads_.size()) spreads_.resize(std::size_t{header.locate} + 1);
    Spread& before = spreads_[header.locate];
    if (now != before && now == Spread::crossed) {
      ++crossed_episodes;
      note(header, ref, "book became crossed");
    }
    if (now != before && now == Spread::locked) {
      ++locked_episodes;
      note(header, ref, "book became locked");
    }
    before = now;
  }

  void note(const itch::Header& header, itch::OrderRef ref, const char* what) {
    if (findings_.size() < kMaxFindings) {
      findings_.push_back({header.timestamp_ns, header.locate, ref, what});
    }
  }

  book::Market<Book> market_;
  std::vector<Spread> spreads_;
  std::vector<bool> reopening_;  // by locate
  std::vector<Finding> findings_;
};

}  // namespace ttt::check
