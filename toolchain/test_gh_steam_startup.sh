#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all -I src/loader -I corpus/downloader \
  toolchain/test_gh_steam_startup.cpp -o "$work/test"
"$work/test"

g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all toolchain/test_gh_server_directory_session.cpp -o "$work/directory"
"$work/directory"

g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all -I src/loader toolchain/test_gh_art_cache.cpp -o "$work/art"
"$work/art"

g++ -std=c++20 -O1 -Wall -Wextra -Werror -pthread -I src/loader \
  toolchain/test_gh_steam_reauth.cpp -o "$work/reauth"
"$work/reauth"
