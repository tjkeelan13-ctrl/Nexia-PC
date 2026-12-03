#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-g++}" -std=c++20 -Wall -Wextra -Werror -pedantic "$here/test_gh_crash_report_controls.cpp" -o "$out/test"
"$out/test"
echo "Crash report confirmations and controller actions passed"
