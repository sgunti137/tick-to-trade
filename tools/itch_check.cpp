// Replays a whole ITCH file through the reference book and reports every correctness check.
// Exits with 1 if the file or the book is wrong.

#include <array>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <string>

#include "cli.hpp"
#include "ttt/check/checker.hpp"
#include "ttt/io/mapped_file.hpp"
#include "ttt/itch/decoder.hpp"

namespace {

using namespace ttt;

void line(const char* name, std::uint64_t value) {
  std::printf("  %-34s %15" PRIu64 "\n", name, value);
}

int check_file(int argc, char** argv) {
  cli::Arguments arguments(argc, argv, "itch_check FILE [--audit-every MESSAGES]");
  const std::string path(arguments.positional(1)[0]);
  const std::uint64_t audit_every = arguments.number("--audit-every", 50'000'000);
  arguments.finish();

  const io::MappedFile file(path);
  itch::FileReader reader(file.bytes());
  check::Checker<> checker;
  std::array<std::uint64_t, 256> by_type{};
  std::array<std::uint64_t, 5> by_status{};
  std::uint64_t messages = 0;
  std::uint64_t audits = 0;
  std::uint64_t failed_audits = 0;

  const auto started = std::chrono::steady_clock::now();
  while (const auto message = reader.next()) {
    ++messages;
    ++by_type[std::to_integer<std::size_t>(message->front())];
    ++by_status[static_cast<std::size_t>(itch::decode(*message, checker))];
    if (audit_every != 0 && messages % audit_every == 0) {
      ++audits;
      failed_audits += checker.audit();
    }
  }
  ++audits;
  failed_audits += checker.audit();
  const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - started;

  const auto status = [&](itch::DecodeStatus s) { return by_status[static_cast<std::size_t>(s)]; };
  const auto result = [&](book::BookResult r) {
    return checker.book_results[static_cast<std::size_t>(r)];
  };
  std::uint64_t securities = 0;
  std::uint64_t orders_left = 0;
  checker.market().for_each([&](const auto& s) {
    securities += s.symbol.view().empty() ? 0U : 1U;
    orders_left += s.book.order_count();
  });

  std::printf("%s\n", path.c_str());
  line("bytes", file.bytes().size());
  line("messages", messages);
  line("securities", securities);
  line("orders left at the end", orders_left);
  std::printf("  %-34s %15.1f\n", "seconds, all checks on", elapsed.count());
  std::printf("  file ended with: %s (session %s)\n", cli::describe(reader.end()),
              reader.complete() ? "complete" : "INCOMPLETE");

  std::printf("\nMessages by type\n");
  for (std::size_t type = 0; type < by_type.size(); ++type) {
    if (by_type[type] == 0) continue;
    char name[8];
    std::snprintf(name, sizeof name, type > 32 && type < 127 ? "%c" : "0x%02x",
                  static_cast<unsigned>(type));
    line(name, by_type[type]);
  }

  std::printf("\nMust be zero\n");
  const std::uint64_t decode_errors = status(itch::DecodeStatus::unknown_type) +
                                      status(itch::DecodeStatus::bad_length) +
                                      status(itch::DecodeStatus::bad_field);
  line("unknown message type", status(itch::DecodeStatus::unknown_type));
  line("wrong length for type", status(itch::DecodeStatus::bad_length));
  line("invalid field value", status(itch::DecodeStatus::bad_field));
  line("unknown order", result(book::BookResult::unknown_order));
  line("duplicate order", result(book::BookResult::duplicate_order));
  line("more shares removed than remain", result(book::BookResult::too_many_shares));
  line("zero shares", result(book::BookResult::zero_shares));
  line("symbol does not match directory", checker.symbol_mismatches);
  std::printf("  %-34s %15" PRIu64 "  (%" PRIu64 " audits)\n", "books whose levels are wrong",
              failed_audits, audits);

  std::printf("\nExpected: books that overlap as a halt ends, until its auction fills arrive\n");
  line("reopening auctions", checker.reopening_auctions);

  std::printf("\nTo explain if not zero (continuous trading only)\n");
  line("book became crossed", checker.crossed_episodes);
  line("book became locked", checker.locked_episodes);
  line("executions checked", checker.executions_checked);
  line("executions away from best price", checker.executions_away_from_best);

  if (!checker.findings().empty()) std::printf("\nFirst findings\n");
  for (const check::Finding& f : checker.findings()) {
    const auto* security = checker.market().find(f.locate);
    const std::string symbol(security != nullptr ? security->symbol.view() : "?");
    std::printf("  %s  %-8s  order %" PRIu64 "  %s\n", cli::clock_time(f.timestamp_ns).c_str(),
                symbol.c_str(), f.ref, f.what.c_str());
  }

  const bool passed =
      reader.complete() && decode_errors == 0 && checker.errors() == 0 && failed_audits == 0;
  std::printf("\n%s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) { return ttt::cli::run(check_file, argc, argv); }
