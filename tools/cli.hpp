#pragma once

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>
#include <vector>

#include "ttt/itch/file_reader.hpp"

namespace ttt::cli {

// Splits arguments into positional ones and `--name value` pairs.
class Arguments {
 public:
  Arguments(int argc, char** argv, std::string_view usage) : usage_(usage) {
    for (int i = 1; i < argc; ++i) {
      const std::string_view text = argv[i];
      if (!text.starts_with("--")) {
        positional_.push_back(text);
      } else if (i + 1 < argc) {
        options_.push_back({text, argv[++i], false});
      } else {
        fail();
      }
    }
  }

  [[nodiscard]] std::vector<std::string_view> positional(std::size_t count) const {
    if (positional_.size() != count) fail();
    return positional_;
  }

  std::uint64_t number(std::string_view name, std::uint64_t fallback) {
    std::uint64_t value = fallback;
    for (Option& option : options_) {
      if (option.name != name) continue;
      const char* const end = option.value.data() + option.value.size();
      const auto [stop, error] = std::from_chars(option.value.data(), end, value);
      if (error != std::errc{} || stop != end) fail();
      option.used = true;
    }
    return value;
  }

  // Call after reading every option, so a misspelled one is an error and not ignored.
  void finish() const {
    for (const Option& option : options_) {
      if (!option.used) fail();
    }
  }

 private:
  struct Option {
    std::string_view name;
    std::string_view value;
    bool used;
  };

  [[noreturn]] void fail() const {
    std::fprintf(stderr, "usage: %.*s\n", static_cast<int>(usage_.size()), usage_.data());
    std::exit(2);
  }

  std::string_view usage_;
  std::vector<std::string_view> positional_;
  std::vector<Option> options_;
};

inline std::string clock_time(std::uint64_t ns) {
  const auto seconds = static_cast<unsigned>(ns / 1'000'000'000);
  char text[48];
  std::snprintf(text, sizeof text, "%02u:%02u:%02u.%09u", seconds / 3600, seconds / 60 % 60,
                seconds % 60, static_cast<unsigned>(ns % 1'000'000'000));
  return text;
}

inline const char* describe(itch::FileEnd end) {
  switch (end) {
    case itch::FileEnd::end_marker:
      return "end of session marker";
    case itch::FileEnd::no_marker:
      return "no end of session marker";
    case itch::FileEnd::truncated:
      return "truncated inside a message";
    case itch::FileEnd::not_reached:
      break;
  }
  return "stopped early";
}

inline int run(int (*body)(int, char**), int argc, char** argv) {
  try {
    return body(argc, argv);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}

}  // namespace ttt::cli
