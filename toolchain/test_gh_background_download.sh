#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
g++ -std=c++20 -O1 -g -pthread -Wall -Wextra -Werror \
  -fsanitize=address,undefined -fno-sanitize-recover=all -I src/loader \
  toolchain/test_gh_background_download.cpp -o "$work/test"
"$work/test"
