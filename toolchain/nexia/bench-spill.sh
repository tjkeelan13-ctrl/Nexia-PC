#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror -I "$root/src/loader" \
  "$root/toolchain/nexia/bench_spill.cpp" -o "$work/bench-spill"
"$work/bench-spill" "$@"
