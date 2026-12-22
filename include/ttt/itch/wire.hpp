#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Unaligned big-endian loads and stores. ITCH packs its fields with no padding, so casting a
// pointer to a struct or an integer type would be undefined behaviour; memcpy is not, and it
// compiles to a single load.
namespace ttt::itch::wire {

template <std::unsigned_integral T>
[[nodiscard]] constexpr T to_from_big_endian(T value) noexcept {
  if constexpr (std::endian::native == std::endian::big || sizeof(T) == 1) {
    return value;
  } else if constexpr (sizeof(T) == 2) {
    return __builtin_bswap16(value);
  } else if constexpr (sizeof(T) == 4) {
    return __builtin_bswap32(value);
  } else {
    static_assert(sizeof(T) == 8);
    return __builtin_bswap64(value);
  }
}

template <std::unsigned_integral T>
[[nodiscard]] inline T load(const std::byte* p) noexcept {
  T value;
  std::memcpy(&value, p, sizeof value);
  return to_from_big_endian(value);
}

template <std::unsigned_integral T>
inline void store(std::byte* p, T value) noexcept {
  value = to_from_big_endian(value);
  std::memcpy(p, &value, sizeof value);
}

// ITCH timestamps are 6 bytes wide. Reading them as 2 + 4 stays inside the field.
[[nodiscard]] inline std::uint64_t load48(const std::byte* p) noexcept {
  return (std::uint64_t{load<std::uint16_t>(p)} << 32) | load<std::uint32_t>(p + 2);
}

inline void store48(std::byte* p, std::uint64_t value) noexcept {
  store(p, static_cast<std::uint16_t>(value >> 32));
  store(p + 2, static_cast<std::uint32_t>(value));
}

}  // namespace ttt::itch::wire
