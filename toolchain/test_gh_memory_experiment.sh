#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror -I src/loader toolchain/test_gh_memory_experiment.cpp -o "$work/test"
"$work/test" "$@"
