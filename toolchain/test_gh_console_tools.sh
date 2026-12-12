#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-g++}" -std=c++20 -DGH_NEXIA_CONSOLE_THEME -DGH_PACKAGED_STEAM_LIBRARY -pedantic -Wall -Wextra -Werror -pthread \
    "$here/test_gh_console_tools.cpp" -o "$out/test"
"$out/test"
echo 'Console utilities passed'
"${CXX:-g++}" -std=c++20 -I "$here/../src/loader" -Wall -Wextra -Werror -pedantic \
    "$here/test_gh_console_tuning.cpp" -o "$out/tuning"
"$out/tuning"
