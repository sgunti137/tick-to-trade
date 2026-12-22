# tick-to-trade

A C++20 trading engine that replays Nasdaq TotalView-ITCH 5.0 market data, rebuilds the order book, and will send orders to a simulated exchange with every stage timed.

**Status:** week 1 of 4. The decoder, reference order book and correctness checks work. Networking, orders and the optimized book come next.

## Build and test

Needs CMake 3.24 or newer and a C++20 compiler (GCC 13 or Clang 18 are tested) on Linux or macOS.

```sh
cmake --preset release && cmake --build --preset release && ctest --preset release
```

Use the `sanitize` preset for address and undefined-behaviour sanitizers. To fuzz, install Clang, build the `fuzz` preset, and run `scripts/fuzz.sh`.

## Try it

This uses a generated feed, so nothing has to be downloaded:

```sh
build/release/itch_gen demo.itch --messages 1000000
build/release/itch_check demo.itch          # replay everything and run the correctness checks
build/release/itch_bbo demo.itch TST0       # best bid and ask over time, as CSV
build/release/itch_bench demo.itch          # throughput
```

For real data, `scripts/download_itch.sh` fetches one trading day from Nasdaq. It needs disk space for both the compressed file (4.7 GB for the default day) and the larger decompressed one.

## Layout

| Path | Contents |
| --- | --- |
| `include/ttt/itch` | Message types, decoder, encoder and file framing |
| `include/ttt/io` | Memory-mapped file |
| `include/ttt/book` | Reference book, and the market that routes messages to one book per security |
| `include/ttt/check` | Correctness checks applied during a replay |
| `include/ttt/gen` | Synthetic feed generator |
| `tools`, `tests`, `fuzz` | Command-line programs, unit tests, fuzz target |

## Design notes

- **Decoder:** checks the length once per message, then reads fixed offsets with `memcpy`. A handler must accept every message type, so forgetting one is a compile error.
- **Reference book:** `std::map` price levels and an `std::unordered_map` of orders. It is deliberately simple, and stays as the speed baseline and answer key for the optimized book.
- **Market:** takes the book type as a template parameter, so the optimized book can be swapped in.

## How correctness is checked

- Every message must decode, and must refer to an order that exists and has enough shares left.
- Price levels are periodically rebuilt from individual orders and compared.
- During continuous trading, crossed or locked books and executions away from the best displayed price are counted and listed to be explained.
- Tests compare the full book after every message with a second model that shares no code with it.
- The generator does not use the book, so a book bug cannot hide in the test data.

## Results

### Correctness on a real day

`itch_check` replays all 353,357,889 messages from 28 November 2025 (12,076 securities, 11.3 GB). Every message decodes, every order reference resolves, and no orders are left on any book at the end.

The first replay found 26 crossed books and 23 executions away from the best price. All of them came from auctions that end a trading halt. The feed announces that trading has resumed just before it reports the auction's fills, so the auction's overlapping orders stay on the book for up to 1.4 ms. The checker now recognises that window and counts it separately. Outside it, the day has no crossed or locked books, and all 8,042,558 executions checked were at the best displayed price.

Nasdaq's file has no end-of-session marker. The checker accepts it because its last message is the feed's own "end of messages" event.

### Throughput

These are the first numbers, before any optimization, from one thread:

| Feed | Decode | Decode + reference book |
| --- | --- | --- |
| Real, 20 million messages from 09:39 to 09:48 | 63.4 million/s (16 ns each) | 1.1 million/s (882 ns each) |
| Synthetic, 10 million messages, 500 symbols | 61.8 million/s (16 ns each) | 3.1 million/s (324 ns each) |

Medians of 3 runs (real) and 5 runs (synthetic) on a shared cloud VM (Intel Xeon, 2.1 GHz, 4 vCPUs) with GCC 13.3 `-O3`. These are averages, not latency percentiles, and a shared VM is noisy. Reproduce the first row with `itch_bench FILE --skip 50000000 --messages 20000000 --runs 3`.
