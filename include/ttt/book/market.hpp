#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include "ttt/book/reference_book.hpp"
#include "ttt/itch/messages.hpp"

namespace ttt::book {

template <class Book>
struct Security {
  itch::Symbol symbol;     // from the stock directory; blank until that arrives
  char trading_state = 0;  // from the latest trading action message
  Book book;
};

// Every security's book, built by applying ITCH messages in order. The book type is a parameter
// so the optimized book can replace the reference book without touching this code.
template <class Book = ReferenceBook>
class Market {
 public:
  using SecurityType = Security<Book>;

  BookResult apply(const itch::AddOrder& m) {
    return at(m.header.locate).book.add(m.ref, m.side, m.price, m.shares);
  }
  BookResult apply(const itch::OrderExecuted& m) {
    return at(m.header.locate).book.reduce(m.ref, m.shares);
  }
  BookResult apply(const itch::OrderExecutedWithPrice& m) {
    return at(m.header.locate).book.reduce(m.ref, m.shares);
  }
  BookResult apply(const itch::OrderCancel& m) {
    return at(m.header.locate).book.reduce(m.ref, m.shares);
  }
  BookResult apply(const itch::OrderDelete& m) { return at(m.header.locate).book.remove(m.ref); }
  BookResult apply(const itch::OrderReplace& m) {
    return at(m.header.locate).book.replace(m.original_ref, m.new_ref, m.price, m.shares);
  }

  BookResult apply(const itch::StockDirectory& m) {
    at(m.header.locate).symbol = m.symbol;
    return BookResult::ok;
  }
  BookResult apply(const itch::TradingAction& m) {
    at(m.header.locate).trading_state = m.state;
    return BookResult::ok;
  }
  BookResult apply(const itch::SystemEvent& m) {
    if (m.event == 'Q') market_hours_ = true;
    if (m.event == 'M') market_hours_ = false;
    return BookResult::ok;
  }

  // Trades against hidden orders, auction prints and corrections leave the displayed book alone.
  BookResult apply(const itch::Trade&) { return BookResult::ok; }
  BookResult apply(const itch::CrossTrade&) { return BookResult::ok; }
  BookResult apply(const itch::BrokenTrade&) { return BookResult::ok; }

  // Lets a Market be passed straight to `itch::decode` when the results do not matter.
  void operator()(const auto& message) { static_cast<void>(apply(message)); }

  [[nodiscard]] const SecurityType* find(itch::StockLocate locate) const noexcept {
    return locate < securities_.size() ? securities_[locate].get() : nullptr;
  }
  [[nodiscard]] bool market_hours() const noexcept { return market_hours_; }

  void for_each(auto&& f) const {
    for (const auto& security : securities_) {
      if (security) f(*security);
    }
  }

 private:
  SecurityType& at(itch::StockLocate locate) {
    if (locate >= securities_.size()) securities_.resize(std::size_t{locate} + 1);
    auto& slot = securities_[locate];
    if (!slot) slot = std::make_unique<SecurityType>();
    return *slot;
  }

  // Locates are small and dense, so a vector indexed by locate needs no hashing.
  std::vector<std::unique_ptr<SecurityType>> securities_;
  bool market_hours_ = false;
};

}  // namespace ttt::book
