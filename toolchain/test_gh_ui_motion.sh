#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
binary=$(mktemp)
trap 'rm -f "$binary"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -pedantic "$root/toolchain/test_gh_ui_motion.cpp" -o "$binary"
"$binary"

"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror "$root/toolchain/test_gh_dashboard_sound.cpp" -o "$binary"
"$binary"

"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror -pthread "$root/toolchain/test_gh_game_volume.cpp" -o "$binary"
"$binary"
