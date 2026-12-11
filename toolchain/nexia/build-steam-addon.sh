#!/usr/bin/env bash
# Build a publisher input for the signed Greenhouse package repository.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
[[ $# -ge 1 && $# -le 2 ]] || { echo "Usage: $0 NEW_OUTPUT_DIRECTORY [ZLIB_ARCHIVE]" >&2; exit 2; }
archive_source=""
if [[ $# == 2 ]]; then archive_source=$(realpath -- "$2"); fi
output=$(realpath -m -- "$1")
[[ ! -e "$output" && ! -L "$output" ]] || { echo "Output already exists: $output" >&2; exit 1; }
mkdir -p -- "$(dirname "$output")"
work=$(mktemp -d -- "$(dirname "$output")/.steam-addon.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cd "$work"
mkdir result

# The original add-on uses this zlib release from the msix-packaging tree.
archive=zlib-1.3.1.tar.gz
verify_archive() {
  printf '%s  %s\n' 9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 "$archive" | sha256sum -c -
}
if [[ -n "$archive_source" ]]; then
  cp -- "$archive_source" "$archive"
  verify_archive
else
  for url in "https://github.com/madler/zlib/releases/download/v1.3.1/$archive" "https://zlib.net/fossils/$archive"; do
    if curl --fail --silent --show-error --location --proto '=https' --proto-redir '=https' \
        --retry 2 --max-time 90 "$url" -o "$archive" && verify_archive; then
      break
    fi
    printf 'Could not obtain the pinned zlib archive from %s\n' "$url" >&2
    rm -f -- "$archive"
  done
  [[ -f "$archive" ]] || { echo 'Both upstream sources failed zlib verification' >&2; exit 1; }
fi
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
