#!/usr/bin/env bash
# Build a publisher input for the signed Greenhouse package repository.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
[[ $# == 1 ]] || { echo "Usage: $0 NEW_OUTPUT_DIRECTORY" >&2; exit 2; }
output=$(realpath -m -- "$1")
[[ ! -e "$output" && ! -L "$output" ]] || { echo "Output already exists: $output" >&2; exit 1; }
mkdir -p -- "$(dirname "$output")"
work=$(mktemp -d -- "$(dirname "$output")/.steam-addon.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cd "$work"
mkdir result

# The original add-on uses this zlib release from the msix-packaging tree.
archive=zlib-1.3.1.tar.gz
curl --fail --silent --show-error --location --retry 3 --max-time 90 \
  "https://zlib.net/fossils/$archive" -o "$archive"
printf '%s  %s\n' 9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 "$archive" | sha256sum -c -
tar -xzf "$archive"
GH_ZLIB_SOURCE="$work/zlib-1.3.1" "$root/toolchain/build-addon.sh" --steam \
  "$root/corpus/addons/steam/steam_addon.cpp" "$work/result/addon.dll" /Brepro /DGH_NEXIA_CONSOLE_THEME
objdump -p result/addon.dll > pe.txt
grep -Fq 'file format pei-x86-64' pe.txt
grep -Eq '[[:space:]]GhAddonInit$' pe.txt

cp "$root/LICENSE" "$root/THIRD-PARTY-NOTICES.md" "$archive" result/
cp zlib-1.3.1/LICENSE result/LICENSE-zlib.txt
(cd result && sha256sum addon.dll > SHA256SUMS.txt)
mv -T result "$output"
