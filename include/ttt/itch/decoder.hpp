#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#include "ttt/itch/messages.hpp"
#include "ttt/itch/wire.hpp"

namespace ttt::itch {

enum class DecodeStatus : std::uint8_t {
  ok,            // decoded and passed to the handler
  skipped,       // valid, but of a type that does not concern the book
  unknown_type,  // not in the specification
  bad_length,    // length does not match the type
  bad_field,     // a field holds a value the specification does not allow
};

[[nodiscard]] constexpr bool is_error(DecodeStatus s) noexcept {
  return s != DecodeStatus::ok && s != DecodeStatus::skipped;
}

// A handler must accept every decoded message, so a forgotten one is a compile error and not
// silent data loss. To ignore the rest deliberately, add `void operator()(const auto&) {}`.
template <class H>
concept MessageHandler =
    std::invocable<H&, const SystemEvent&> && std::invocable<H&, const StockDirectory&> &&
    std::invocable<H&, const TradingAction&> && std::invocable<H&, const AddOrder&> &&
    std::invocable<H&, const OrderExecuted&> && std::invocable<H&, const OrderExecutedWithPrice&> &&
    std::invocable<H&, const OrderCancel&> && std::invocable<H&, const OrderDelete&> &&
    std::invocable<H&, const OrderReplace&> && std::invocable<H&, const Trade&> &&
    std::invocable<H&, const CrossTrade&> && std::invocable<H&, const BrokenTrade&>;

namespace detail {

inline Header header(const std::byte* p) noexcept {
  return {wire::load<std::uint16_t>(p + 1), wire::load<std::uint16_t>(p + 3), wire::load48(p + 5)};
}

inline Symbol symbol(const std::byte* p) noexcept {
  Symbol s;
  std::memcpy(s.chars.data(), p, s.chars.size());
  return s;
}

inline char character(const std::byte* p) noexcept { return std::to_integer<char>(*p); }

inline Price price(const std::byte* p) noexcept { return {wire::load<std::uint32_t>(p)}; }

inline bool valid_side(char c) noexcept { return c == 'B' || c == 'S'; }

}  // namespace detail

// Decodes one message and passes it to the handler. `message` is exactly one message without its
// length prefix. The handler is called only when the result is `ok`, and no input, however
// malformed, causes a read outside `message`.
template <MessageHandler Handler>
DecodeStatus decode(std::span<const std::byte> message, Handler&& handler) {
  using wire::load;
  if (message.empty()) return DecodeStatus::bad_length;

  const std::byte* const p = message.data();
  const char type = detail::character(p);
  const std::size_t expected = message_length(type);
  if (expected == 0) return DecodeStatus::unknown_type;
  // The one bounds check: every fixed offset below is within the length for its type.
  if (message.size() != expected) return DecodeStatus::bad_length;

  switch (type) {
    case AddOrder::kType:
    case AddOrder::kTypeAttributed: {
      const char side = detail::character(p + 19);
      if (!detail::valid_side(side)) return DecodeStatus::bad_field;
      handler(AddOrder{detail::header(p), load<std::uint64_t>(p + 11), Side{side},
                       load<std::uint32_t>(p + 20), detail::symbol(p + 24), detail::price(p + 32)});
      return DecodeStatus::ok;
    }
    case OrderDelete::kType:
      handler(OrderDelete{detail::header(p), load<std::uint64_t>(p + 11)});
      return DecodeStatus::ok;
    case OrderReplace::kType:
      handler(OrderReplace{detail::header(p), load<std::uint64_t>(p + 11),
                           load<std::uint64_t>(p + 19), load<std::uint32_t>(p + 27),
                           detail::price(p + 31)});
      return DecodeStatus::ok;
    case OrderExecuted::kType:
      handler(OrderExecuted{detail::header(p), load<std::uint64_t>(p + 11),
                            load<std::uint32_t>(p + 19), load<std::uint64_t>(p + 23)});
      return DecodeStatus::ok;
    case OrderExecutedWithPrice::kType: {
      const char printable = detail::character(p + 31);
      if (printable != 'Y' && printable != 'N') return DecodeStatus::bad_field;
      handler(OrderExecutedWithPrice{detail::header(p), load<std::uint64_t>(p + 11),
                                     load<std::uint32_t>(p + 19), load<std::uint64_t>(p + 23),
                                     printable == 'Y', detail::price(p + 32)});
      return DecodeStatus::ok;
    }
    case OrderCancel::kType:
      handler(
          OrderCancel{detail::header(p), load<std::uint64_t>(p + 11), load<std::uint32_t>(p + 19)});
      return DecodeStatus::ok;
    case Trade::kType: {
      const char side = detail::character(p + 19);
      if (!detail::valid_side(side)) return DecodeStatus::bad_field;
      handler(Trade{detail::header(p), load<std::uint64_t>(p + 11), Side{side},
                    load<std::uint32_t>(p + 20), detail::symbol(p + 24), detail::price(p + 32),
                    load<std::uint64_t>(p + 36)});
      return DecodeStatus::ok;
    }
    case CrossTrade::kType:
      handler(CrossTrade{detail::header(p), load<std::uint64_t>(p + 11), detail::symbol(p + 19),
                         detail::price(p + 27), load<std::uint64_t>(p + 31),
                         detail::character(p + 39)});
      return DecodeStatus::ok;
    case BrokenTrade::kType:
      handler(BrokenTrade{detail::header(p), load<std::uint64_t>(p + 11)});
      return DecodeStatus::ok;
    case SystemEvent::kType:
      handler(SystemEvent{detail::header(p), detail::character(p + 11)});
      return DecodeStatus::ok;
    case StockDirectory::kType:
      handler(
          StockDirectory{detail::header(p), detail::symbol(p + 11), load<std::uint32_t>(p + 21)});
      return DecodeStatus::ok;
    case TradingAction::kType:
      handler(TradingAction{detail::header(p), detail::symbol(p + 11), detail::character(p + 19)});
      return DecodeStatus::ok;
    default:
      return DecodeStatus::skipped;
  }
}

}  // namespace ttt::itch
