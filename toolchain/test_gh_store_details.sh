#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -Werror -I src/loader toolchain/test_gh_store_details.cpp -o "$work/store"
"$work/store"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread -I src/loader toolchain/test_gh_store_cache.cpp -o "$work/cache"
"$work/cache" "$work"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread -I src/loader toolchain/test_gh_store_handoff.cpp -o "$work/handoff"
"$work/handoff"
