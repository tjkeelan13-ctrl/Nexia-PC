#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all -I corpus/downloader \
  toolchain/test_gh_cdn_transport.cpp -o "$work/test"
"$work/test"

${CXX:-g++} -std=c++17 -O2 -Wall -Wextra -Werror toolchain/test_gh_cm_directory.cpp -o "$work/cm-directory"
"$work/cm-directory"

${CXX:-g++} -std=c++17 -O2 -Wall -Wextra -Werror toolchain/test_gh_cm_routes.cpp -o "$work/cm-routes"
"$work/cm-routes"
