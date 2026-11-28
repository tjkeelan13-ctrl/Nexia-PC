#!/usr/bin/env bash
set -euo pipefail

repo="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

"${CXX:-c++}" -std=c++20 -Wall -Wextra -Wpedantic -Werror \
    -I "$repo/src/loader" "$repo/toolchain/test_gh_split_compositor.cpp" -o "$work/compositor"
"$work/compositor" "$@"
