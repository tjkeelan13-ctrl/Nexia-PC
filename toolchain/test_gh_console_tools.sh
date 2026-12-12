#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-g++}" -std=c++20 -pedantic -Wall -Wextra -Werror -pthread \
    "$here/test_gh_console_tools.cpp" -o "$out/test"
"$out/test"
echo 'Console utilities passed'
