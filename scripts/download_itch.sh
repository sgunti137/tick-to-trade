#!/usr/bin/env bash
# Downloads and decompresses one day of Nasdaq TotalView-ITCH 5.0 data into data/.
#
#   scripts/download_itch.sh [FILE]
#
# The default, 28 November 2025, was a shortened session and is one of the smaller recent files:
# 4.7 GB compressed. See https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/ for the others. The data belongs
# to Nasdaq, so do not commit it.
set -euo pipefail

file="${1:-S112825-v50.txt.gz}"
base="https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH"
cd "$(dirname "$0")/.."
mkdir -p data

output="data/$(basename "$file" .gz)"
output="${output%.txt}.itch"
if [[ -e "$output" ]]; then
  echo "$output already exists"
  exit 0
fi

# Continues a partial download if an earlier attempt was interrupted.
curl --fail --location --retry 5 --continue-at - --output "data/$file" "$base/$file"
gzip --decompress --stdout "data/$file" > "$output.partial"
mv "$output.partial" "$output"
echo "wrote $output; data/$file can now be deleted"
