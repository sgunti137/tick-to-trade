// Writes a synthetic ITCH trading day, so tests and visitors do not need Nasdaq's data.

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>

#include "cli.hpp"
#include "ttt/gen/feed_generator.hpp"

namespace {

using namespace ttt;

int generate(int argc, char** argv) {
  cli::Arguments arguments(argc, argv, "itch_gen FILE [--messages N] [--symbols N] [--seed N]");
  const std::string path(arguments.positional(1)[0]);
  gen::FeedConfig config;
  config.messages = arguments.number("--messages", config.messages);
  config.seed = arguments.number("--seed", config.seed);
  const std::uint64_t symbols = arguments.number("--symbols", config.symbols);
  arguments.finish();
  if (symbols < 1 || symbols > 9'999) throw std::invalid_argument("--symbols must be 1 to 9999");
  config.symbols = static_cast<std::uint16_t>(symbols);

  const auto close = [](std::FILE* f) { static_cast<void>(std::fclose(f)); };
  std::unique_ptr<std::FILE, decltype(close)> file(std::fopen(path.c_str(), "wb"), close);
  if (!file) throw std::runtime_error("cannot open " + path);

  itch::Buffer buffer;
  gen::FeedGenerator(config).run(buffer, [&](itch::Buffer& out) {
    if (std::fwrite(out.data(), 1, out.size(), file.get()) != out.size()) {
      throw std::runtime_error("cannot write " + path);
    }
    out.clear();
  });
  if (std::fflush(file.get()) != 0) throw std::runtime_error("cannot write " + path);
  return 0;
}

}  // namespace

int main(int argc, char** argv) { return ttt::cli::run(generate, argc, argv); }
