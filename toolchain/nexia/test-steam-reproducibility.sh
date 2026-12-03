#!/usr/bin/env bash
# Rebuild from a differently named checkout to catch paths embedded in the DLL.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
publisher=$(realpath "${1:?pass the staged steam-addon directory}")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
checkout="$scratch/second/independent-checkout"
mkdir -p "$checkout"
git -C "$root" archive HEAD | tar -x -C "$checkout"
ln -s "$root/toolchain/xwin-sdk" "$checkout/toolchain/xwin-sdk"
"$checkout/toolchain/nexia/build-steam-addon.sh" "$scratch/second-provider" "$publisher/zlib-1.3.1.tar.gz"
cmp "$publisher/addon.dll" "$scratch/second-provider/addon.dll"
echo 'Steam provider matched byte for byte across independent checkout and build paths.'
