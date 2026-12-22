#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "ttt/itch/messages.hpp"
#include "ttt/itch/wire.hpp"

// The reverse of the decoder. Each `append` adds one length-prefixed message to a buffer, in the
// same framing as Nasdaq's files. Fields the project does not decode are written as spaces.
namespace ttt::itch {

using Buffer = std::vector<std::byte>;

namespace detail {

inline std::byte* start(Buffer& out, char type, std::size_t length, const Header& h) {
  const std::size_t at = out.size();
  out.resize(at + 2 + length, std::byte{' '});
  std::byte* const prefix = out.data() + at;
  wire::store(prefix, static_cast<std::uint16_t>(length));
  std::byte* const p = prefix + 2;
  p[0] = static_cast<std::byte>(type);
  wire::store(p + 1, h.locate);
  wire::store(p + 3, h.tracking);
  wire::store48(p + 5, h.timestamp_ns);
  return p;
}

inline void put(std::byte* p, char c) { *p = static_cast<std::byte>(c); }
inline void put(std::byte* p, const Symbol& s) { std::memcpy(p, s.chars.data(), s.chars.size()); }
inline void put(std::byte* p, Price price) { wire::store(p, price.raw); }

}  // namespace detail

inline void append(Buffer& out, const SystemEvent& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  detail::put(p + 11, m.event);
}

inline void append(Buffer& out, const StockDirectory& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  detail::put(p + 11, m.symbol);
  wire::store(p + 21, m.round_lot);
}

inline void append(Buffer& out, const TradingAction& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  detail::put(p + 11, m.symbol);
  detail::put(p + 19, m.state);
}

inline void append(Buffer& out, const AddOrder& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.ref);
  detail::put(p + 19, static_cast<char>(m.side));
  wire::store(p + 20, m.shares);
  detail::put(p + 24, m.symbol);
  detail::put(p + 32, m.price);
}

inline void append(Buffer& out, const OrderExecuted& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.ref);
  wire::store(p + 19, m.shares);
  wire::store(p + 23, m.match);
}

inline void append(Buffer& out, const OrderExecutedWithPrice& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.ref);
  wire::store(p + 19, m.shares);
  wire::store(p + 23, m.match);
  detail::put(p + 31, m.printable ? 'Y' : 'N');
  detail::put(p + 32, m.price);
}

inline void append(Buffer& out, const OrderCancel& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.ref);
  wire::store(p + 19, m.shares);
}

inline void append(Buffer& out, const OrderDelete& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.ref);
}

inline void append(Buffer& out, const OrderReplace& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.original_ref);
  wire::store(p + 19, m.new_ref);
  wire::store(p + 27, m.shares);
  detail::put(p + 31, m.price);
}

inline void append(Buffer& out, const Trade& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.ref);
  detail::put(p + 19, static_cast<char>(m.side));
  wire::store(p + 20, m.shares);
  detail::put(p + 24, m.symbol);
  detail::put(p + 32, m.price);
  wire::store(p + 36, m.match);
}

inline void append(Buffer& out, const CrossTrade& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.shares);
  detail::put(p + 19, m.symbol);
  detail::put(p + 27, m.price);
  wire::store(p + 31, m.match);
  detail::put(p + 39, m.cross_type);
}

inline void append(Buffer& out, const BrokenTrade& m) {
  std::byte* p = detail::start(out, m.kType, m.kLength, m.header);
  wire::store(p + 11, m.match);
}

// The zero-length message that marks a complete session.
inline void append_end_marker(Buffer& out) { out.insert(out.end(), 2, std::byte{0}); }

}  // namespace ttt::itch
