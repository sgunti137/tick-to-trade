// Feeds arbitrary bytes through the file reader, decoder and book. Sanitizers catch memory
// errors, and the audit catches input that leaves the book inconsistent.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

#include "ttt/check/checker.hpp"
#include "ttt/itch/decoder.hpp"
#include "ttt/itch/file_reader.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  using namespace ttt;
  itch::FileReader reader(std::as_bytes(std::span(data, size)));
  check::Checker<> checker;
  while (const auto message = reader.next()) {
    static_cast<void>(itch::decode(*message, checker));
  }
  if (checker.audit() != 0) std::abort();
  return 0;
}
