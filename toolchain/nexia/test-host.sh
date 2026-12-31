#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

python3 toolchain/ghcompat.py check --manifest /dev/null
python3 toolchain/nexia/test-steam-title-routes.py
python3 toolchain/nexia/test-cef-menu.py
python3 toolchain/nexia/test-idle-pump.py
python3 toolchain/nexia/test-game-pointer.py
g++ -std=c++20 -O2 -Wall -Wextra -Werror -I src/loader toolchain/test_gh_rgba_rows.cpp -o "$work/rgba"
"$work/rgba"
gcc -std=c11 -O2 -Wall -Wextra -Werror -I toolchain/nexia/mesa toolchain/test_gh_sprite.c -o "$work/sprites" -lm
"$work/sprites"
gcc -std=c11 -O2 -Wall -Wextra -Werror -I toolchain/nexia/mesa toolchain/test_gh_sprite_rows.c -o "$work/rows" -lm
"$work/rows"
python3 toolchain/nexia/test-sdk-imports.py
python3 toolchain/nexia/test-mesa-payload.py
python3 toolchain/nexia/test-window-startup.py --emit "$work"
for test in mods zip inflate web; do
  "toolchain/test_gh_$test.sh"
done

g++ -std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I src/loader toolchain/test_gh_json.cpp -o "$work/test_json"
"$work/test_json" corpus/titles/*.ghtitle.json corpus/themes/*/theme.json

g++ -std=c++20 -O1 -I src/loader \
  toolchain/test_gh_crash.cpp -o "$work/test_crash"
"$work/test_crash"

gcc -O2 -c tests/x86/cases.c -o "$work/cases.o"
g++ -std=c++20 -O2 -I src/loader/x86 tests/x86/test_cpu.cpp "$work/cases.o" -o "$work/test_cpu"
"$work/test_cpu"
