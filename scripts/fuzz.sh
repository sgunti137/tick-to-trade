#!/usr/bin/env bash
# Fuzzes the decoder and book, starting from small valid feeds.
#
#   scripts/fuzz.sh [BUILD_DIR] [SECONDS]
set -euo pipefail

build="${1:-build/fuzz}"
seconds="${2:-60}"
corpus="$build/corpus"
mkdir -p "$corpus"
for seed in 1 2 3 4 5 6 7 8; do
  "$build/itch_gen" "$corpus/seed-$seed" --messages $((seed * 12)) --symbols 1 --seed "$seed"
done
"$build/fuzz_replay" -max_total_time="$seconds" -max_len=4096 -timeout=10 \
  -artifact_prefix="$build/" -print_final_stats=1 "$corpus"
