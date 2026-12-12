#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
g++ -std=c++20 -O2 -pthread -I "$root/src/loader" "$root/toolchain/test_gh_store_catalog.cpp" -o "$work/catalog"
"$work/catalog" "$@"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -I "$root/src/loader" "$root/toolchain/test_gh_store_navigation.cpp" -o "$work/navigation"
"$work/navigation"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -I "$root/src/loader" "$root/toolchain/test_gh_store_discover.cpp" -o "$work/discover"
"$work/discover"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread -I "$root/src/loader" "$root/toolchain/test_gh_store_wishlist.cpp" -o "$work/wishlist"
"$work/wishlist"
