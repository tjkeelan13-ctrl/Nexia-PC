#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror \
  toolchain/test_gh_injected_messages.cpp -o "$work/test_gh_injected_messages"
"$work/test_gh_injected_messages"
printf 'test_gh_injected_messages: all passed\n'
