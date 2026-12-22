// Measures single-threaded throughput: decoding alone, then decoding plus the reference book.
//
// The messages are copied into memory first, so the disk is not part of the result. With --skip,
// the book is built through the earlier messages before the clock starts.

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <string>
#include <vector>

#include "cli.hpp"
#include "ttt/book/market.hpp"
#include "ttt/io/mapped_file.hpp"
#include "ttt/itch/decoder.hpp"

namespace {

using namespace ttt;
using Clock = std::chrono::steady_clock;

// Uses every decoded field that a book would, so the compiler cannot drop the decoding.
struct Consumer {
  std::uint64_t sum = 0;
  void operator()(const itch::AddOrder& m) {
    sum += m.ref ^ m.shares ^ m.price.raw ^ static_cast<std::uint64_t>(m.side) ^ m.header.locate;
  }
  void operator()(const itch::OrderReplace& m) {
    sum += m.original_ref ^ m.new_ref ^ m.shares ^ m.price.raw ^ m.header.locate;
  }
  void operator()(const itch::OrderDelete& m) { sum += m.ref ^ m.header.locate; }
  void operator()(const itch::OrderExecuted& m) { sum += m.ref ^ m.shares ^ m.header.locate; }
  void operator()(const itch::OrderExecutedWithPrice& m) {
    sum += m.ref ^ m.shares ^ m.header.locate;
  }
  void operator()(const itch::OrderCancel& m) { sum += m.ref ^ m.shares ^ m.header.locate; }
  void operator()(const auto& m) { sum += m.header.timestamp_ns; }
};

template <class Handler>
double seconds(std::span<const std::byte> bytes, Handler& handler) {
  itch::FileReader reader(bytes);
  const auto started = Clock::now();
  while (const auto message = reader.next()) {
    static_cast<void>(itch::decode(*message, handler));
  }
  return std::chrono::duration<double>(Clock::now() - started).count();
}

void report(const char* name, std::vector<double> runs, std::uint64_t messages) {
  std::sort(runs.begin(), runs.end());
  const double count = static_cast<double>(messages);
  const auto rate = [&](double s) { return count / s / 1e6; };
  std::printf("%-26s %8.1f %8.1f %8.1f %12.1f\n", name, rate(runs.back()),
              rate(runs[runs.size() / 2]), rate(runs.front()), runs[runs.size() / 2] / count * 1e9);
}

int bench(int argc, char** argv) {
  cli::Arguments arguments(argc, argv, "itch_bench FILE [--messages N] [--skip N] [--runs N]");
  const std::string path(arguments.positional(1)[0]);
  const std::uint64_t limit = arguments.number("--messages", 50'000'000);
  const std::uint64_t skip = arguments.number("--skip", 0);
  const std::uint64_t runs = std::max<std::uint64_t>(arguments.number("--runs", 5), 1);
  arguments.finish();

  const io::MappedFile file(path);
  itch::FileReader reader(file.bytes());
  for (std::uint64_t i = 0; i < skip && reader.next(); ++i) {
  }
  const std::size_t begin = reader.offset();
  std::uint64_t messages = 0;
  while (messages < limit && reader.next()) ++messages;
  if (messages == 0) {
    std::fprintf(stderr, "error: no messages in the chosen range\n");
    return 1;
  }
  const auto range = file.bytes().subspan(begin, reader.offset() - begin);
  const std::vector<std::byte> memory(range.begin(), range.end());

  std::vector<double> decode_runs;
  std::vector<double> book_runs;
  std::uint64_t sink = 0;
  for (std::uint64_t i = 0; i < runs; ++i) {
    Consumer consumer;
    decode_runs.push_back(seconds(memory, consumer));
    sink ^= consumer.sum;

    book::Market<> market;
    seconds(file.bytes().first(begin), market);  // untimed: the state of the book at the start
    book_runs.push_back(seconds(memory, market));
    market.for_each([&](const auto& s) { sink ^= s.book.order_count(); });
  }

  std::printf("%" PRIu64 " messages, %zu bytes, %" PRIu64 " runs, checksum %016" PRIx64 "\n\n",
              messages, memory.size(), runs, sink);
  std::printf("%-26s %8s %8s %8s %12s\n", "million messages/second", "worst", "median", "best",
              "median ns");
  report("decode", decode_runs, messages);
  report("decode + reference book", book_runs, messages);
  return 0;
}

}  // namespace

int main(int argc, char** argv) { return ttt::cli::run(bench, argc, argv); }
