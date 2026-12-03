#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
g++ -std=c++20 -Wall -Wextra -Werror -I src/loader toolchain/test_gh_guide_downloads.cpp -o "$work/test"
"$work/test"
