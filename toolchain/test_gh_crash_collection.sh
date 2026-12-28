#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"${CXX:-g++}" -std=c++20 -O1 -g -Wall -Wextra -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=all -DGH_NEXIA_CRASH_COLLECTION_TEST \
    -I src/loader toolchain/test_gh_crash_collection.cpp -o "$work/test"
"$work/test"

"${CXX:-g++}" -std=c++20 -O1 -g -Wall -Wextra -Werror -pthread \
    -fsanitize=address,undefined -fno-sanitize-recover=all -DGH_NEXIA_CRASH_COLLECTION_TEST \
    -I src/loader toolchain/test_gh_gameplay.cpp -o "$work/gameplay"
"$work/gameplay"
