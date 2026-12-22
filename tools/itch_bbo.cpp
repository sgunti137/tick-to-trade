// Prints a CSV line each time the best bid or ask of one symbol changes.

#include <cinttypes>
#include <cstdio>
#include <optional>
#include <string>

#include "cli.hpp"
#include "ttt/book/market.hpp"
#include "ttt/io/mapped_file.hpp"
#include "ttt/itch/decoder.hpp"

namespace {

using namespace ttt;

void print_quote(const std::optional<book::Quote>& quote) {
  if (quote) {
    std::printf(",%" PRIu32 ".%04" PRIu32 ",%" PRIu64, quote->price.raw / itch::Price::kScale,
                quote->price.raw % itch::Price::kScale, quote->shares);
  } else {
    std::printf(",,");
  }
}

// Builds only the requested security's book, which keeps a full day quick to scan.
class BestQuotePrinter {
 public:
  explicit BestQuotePrinter(std::string symbol) : symbol_(std::move(symbol)) {}

  void operator()(const itch::StockDirectory& m) {
    if (m.symbol.view() == symbol_) locate_ = m.header.locate;
  }

  void operator()(const auto& m) {
    if (!locate_ || m.header.locate != *locate_) return;
    market_(m);
    const auto* security = market_.find(*locate_);
    const book::BestQuotes now = security->book.best();
    if (now == last_) return;
    last_ = now;
    std::printf("%s", cli::clock_time(m.header.timestamp_ns).c_str());
    print_quote(now.bid);
    print_quote(now.ask);
    std::printf("\n");
  }

  [[nodiscard]] bool found() const noexcept { return locate_.has_value(); }

 private:
  std::string symbol_;
  std::optional<itch::StockLocate> locate_;
  book::Market<> market_;
  book::BestQuotes last_;
};

int print_best(int argc, char** argv) {
  cli::Arguments arguments(argc, argv, "itch_bbo FILE SYMBOL");
  const auto positional = arguments.positional(2);
  arguments.finish();

  const io::MappedFile file{std::string(positional[0])};
  itch::FileReader reader(file.bytes());
  BestQuotePrinter printer{std::string(positional[1])};
  std::printf("time,bid_price,bid_shares,ask_price,ask_shares\n");
  std::uint64_t errors = 0;
  while (const auto message = reader.next()) {
    errors += itch::is_error(itch::decode(*message, printer)) ? 1U : 0U;
  }
  if (!printer.found()) {
    std::fprintf(stderr, "error: symbol is not in this file's stock directory\n");
    return 1;
  }
  if (errors != 0 || !reader.complete()) {
    std::fprintf(stderr, "error: %" PRIu64 " messages failed to decode; file ended with: %s\n",
                 errors, cli::describe(reader.end()));
    return 1;
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) { return ttt::cli::run(print_best, argc, argv); }
