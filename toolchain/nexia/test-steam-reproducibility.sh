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
builder="$checkout/toolchain/nexia/build-steam-addon.sh"
mkdir "$scratch/bin"
export ZLIB_FIXTURE_ARCHIVE="$publisher/zlib-1.3.1.tar.gz" ZLIB_FIXTURE_REQUESTS="$scratch/requests"
cat >"$scratch/bin/curl" <<'CURL'
#!/usr/bin/env bash
set -eu
while [[ "$1" != https://* ]]; do shift; done
[[ "$2" == -o ]]
printf '%s\n' "$1" >> "$ZLIB_FIXTURE_REQUESTS"
case "$1" in
  https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz) printf 'corrupt response' > "$3" ;;
  https://zlib.net/fossils/zlib-1.3.1.tar.gz) cp "$ZLIB_FIXTURE_ARCHIVE" "$3" ;;
  *) exit 1 ;;
esac
CURL
chmod +x "$scratch/bin/curl"
export PATH="$scratch/bin:$PATH"
printf 'truncated source' >"$scratch/invalid"
if "$builder" "$scratch/bad-local" "$scratch/invalid" || [[ -e "$ZLIB_FIXTURE_REQUESTS" ]]; then
  echo 'Unverified local input must fail without using the network' >&2; exit 1
fi
if ZLIB_FIXTURE_ARCHIVE="$scratch/invalid" "$builder" "$scratch/bad-mirrors" || [[ -e "$scratch/bad-mirrors" ]]; then
  echo 'Unverified mirrors must fail without staging an add-on' >&2; exit 1
fi
: > "$ZLIB_FIXTURE_REQUESTS"
"$builder" "$scratch/second-provider"
[[ $(wc -l < "$ZLIB_FIXTURE_REQUESTS") == 2 ]]
cmp "$ZLIB_FIXTURE_ARCHIVE" "$scratch/second-provider/zlib-1.3.1.tar.gz"
cmp "$publisher/addon.dll" "$scratch/second-provider/addon.dll"
echo 'Steam provider matched byte for byte across independent checkout and build paths.'
