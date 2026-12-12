#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all -pthread -I src/loader toolchain/test_gh_session_outcome.cpp -o "$work/test"
"$work/test"

g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all -pthread -I src/loader toolchain/test_gh_crash_trace.cpp -o "$work/test_trace"
"$work/test_trace"

g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all -I src/loader toolchain/test_gh_local_history.cpp -o "$work/test_history"
"$work/test_history"

python3 toolchain/nexia/test-launcher-sites.py
