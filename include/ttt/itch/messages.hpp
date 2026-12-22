#pragma once

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <string_view>

// Decoded Nasdaq TotalView-ITCH 5.0 messages, in host byte order.
// https://nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf
namespace ttt::itch {

// Fixed point with four implied decimal places: 1234500 is $123.45.
struct Price {
  static constexpr std::uint32_t kScale = 10'000;
  std::uint32_t raw = 0;
  friend constexpr auto operator<=>(Price, Price) = default;
};

enum class Side : char { buy = 'B', sell = 'S' };

using Shares = std::uint32_t;
using OrderRef = std::uint64_t;     // unique for the trading day
using StockLocate = std::uint16_t;  // per-day index of a security; 0 for system-wide messages

// Eight characters, padded on the right with spaces.
struct Symbol {
  std::array<char, 8> chars{};

  [[nodiscard]] constexpr std::string_view view() const noexcept {
    std::string_view text(chars.data(), chars.size());
    const auto last = text.find_last_not_of(' ');
    return last == std::string_view::npos ? std::string_view{} : text.substr(0, last + 1);
  }
  friend constexpr bool operator==(const Symbol&, const Symbol&) = default;
};

struct Header {
  StockLocate locate = 0;
  std::uint16_t tracking = 0;
  std::uint64_t timestamp_ns = 0;  // since midnight, US Eastern time
};

struct SystemEvent {
  static constexpr char kType = 'S';
  static constexpr std::size_t kLength = 12;
  Header header;
  char event = 0;  // O, S, Q, M, E, C in the order they occur during the day
};

struct StockDirectory {
  static constexpr char kType = 'R';
  static constexpr std::size_t kLength = 39;
  Header header;
  Symbol symbol;
  std::uint32_t round_lot = 0;
};

struct TradingAction {
  static constexpr char kType = 'H';
  static constexpr std::size_t kLength = 25;
  Header header;
  Symbol symbol;
  char state = 0;  // H halted, P paused, Q quotation only, T trading
};

// Types 'A' (anonymous) and 'F' (with market participant) carry the same book information.
struct AddOrder {
  static constexpr char kType = 'A';
  static constexpr std::size_t kLength = 36;
  static constexpr char kTypeAttributed = 'F';
  static constexpr std::size_t kLengthAttributed = 40;
  Header header;
  OrderRef ref = 0;
  Side side = Side::buy;
  Shares shares = 0;
  Symbol symbol;
  Price price;
};

struct OrderExecuted {
  static constexpr char kType = 'E';
  static constexpr std::size_t kLength = 31;
  Header header;
  OrderRef ref = 0;
  Shares shares = 0;
  std::uint64_t match = 0;
};

// Executed at a price other than the order's displayed price.
struct OrderExecutedWithPrice {
  static constexpr char kType = 'C';
  static constexpr std::size_t kLength = 36;
  Header header;
  OrderRef ref = 0;
  Shares shares = 0;
  std::uint64_t match = 0;
  bool printable = false;  // false when a later bulk print, such as a cross, includes the shares
  Price price;
};

struct OrderCancel {
  static constexpr char kType = 'X';
  static constexpr std::size_t kLength = 23;
  Header header;
  OrderRef ref = 0;
  Shares shares = 0;  // removed from the order, not remaining
};

struct OrderDelete {
  static constexpr char kType = 'D';
  static constexpr std::size_t kLength = 19;
  Header header;
  OrderRef ref = 0;
};

// The new order keeps the side and symbol of the original and loses its time priority.
struct OrderReplace {
  static constexpr char kType = 'U';
  static constexpr std::size_t kLength = 35;
  Header header;
  OrderRef original_ref = 0;
  OrderRef new_ref = 0;
  Shares shares = 0;
  Price price;
};

// Execution against a non-displayed order. Does not change the displayed book.
struct Trade {
  static constexpr char kType = 'P';
  static constexpr std::size_t kLength = 44;
  Header header;
  OrderRef ref = 0;
  Side side = Side::buy;
  Shares shares = 0;
  Symbol symbol;
  Price price;
  std::uint64_t match = 0;
};

// Opening, closing, halt or IPO auction print. Does not change the displayed book.
struct CrossTrade {
  static constexpr char kType = 'Q';
  static constexpr std::size_t kLength = 40;
  Header header;
  std::uint64_t shares = 0;
  Symbol symbol;
  Price price;
  std::uint64_t match = 0;
  char cross_type = 0;
};

struct BrokenTrade {
  static constexpr char kType = 'B';
  static constexpr std::size_t kLength = 19;
  Header header;
  std::uint64_t match = 0;
};

// Length of every message type in the specification, or 0 for a type it does not define.
[[nodiscard]] constexpr std::size_t message_length(char type) noexcept {
  switch (type) {
    case SystemEvent::kType:
      return SystemEvent::kLength;
    case StockDirectory::kType:
      return StockDirectory::kLength;
    case TradingAction::kType:
      return TradingAction::kLength;
    case AddOrder::kType:
      return AddOrder::kLength;
    case AddOrder::kTypeAttributed:
      return AddOrder::kLengthAttributed;
    case OrderExecuted::kType:
      return OrderExecuted::kLength;
    case OrderExecutedWithPrice::kType:
      return OrderExecutedWithPrice::kLength;
    case OrderCancel::kType:
      return OrderCancel::kLength;
    case OrderDelete::kType:
      return OrderDelete::kLength;
    case OrderReplace::kType:
      return OrderReplace::kLength;
    case Trade::kType:
      return Trade::kLength;
    case CrossTrade::kType:
      return CrossTrade::kLength;
    case BrokenTrade::kType:
      return BrokenTrade::kLength;
    case 'Y':
      return 20;  // Reg SHO restriction
    case 'L':
      return 26;  // market participant position
    case 'V':
      return 35;  // market-wide circuit breaker levels
    case 'W':
      return 12;  // market-wide circuit breaker status
    case 'K':
      return 28;  // IPO quoting period
    case 'J':
      return 35;  // limit up / limit down auction collar
    case 'h':
      return 21;  // operational halt
    case 'I':
      return 50;  // net order imbalance
    case 'N':
      return 20;  // retail price improvement
    case 'O':
      return 48;  // direct listing with capital raise
    default:
      return 0;
  }
}

}  // namespace ttt::itch
