#!/usr/bin/env bash
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

"${CXX:-g++}" -std=c++20 -Wall -Wextra -Werror -pedantic \
  "$here/test_gh_ui_dashboard.cpp" -o "$out/test"
"$out/test"
echo "Dashboard navigation, status and labels: passed"
