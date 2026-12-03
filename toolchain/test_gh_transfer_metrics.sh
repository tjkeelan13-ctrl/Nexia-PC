#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"${CXX:-g++}" -std=c++20 -O1 -g -Wall -Wextra -Werror -pthread \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I src/loader -I corpus/downloader toolchain/test_gh_transfer_metrics.cpp -o "$work/test"
"$work/test"
printf '%s\n' "Transfer counters and optional add-on ABI fields verified"
