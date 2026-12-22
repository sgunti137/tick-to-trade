#pragma once

#include <algorithm>
#include <span>
#include <string_view>

#include "ttt/itch/encoder.hpp"
#include "ttt/itch/messages.hpp"

namespace ttt::test {

inline itch::Symbol symbol(std::string_view text) {
  itch::Symbol s;
  s.chars.fill(' ');
  std::copy(text.begin(), text.end(), s.chars.begin());
  return s;
}

// One encoded message without its length prefix.
template <class Message>
itch::Buffer body(const Message& message) {
  itch::Buffer out;
  itch::append(out, message);
  out.erase(out.begin(), out.begin() + 2);
  return out;
}

}  // namespace ttt::test
