#!/usr/bin/env bash
# Fetch the vendor inputs for the Nexia v0.1 launcher on an x86-64 Linux host.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
[ "${1:-}" = --accept-microsoft-license ] || {
  echo "Usage: $0 --accept-microsoft-license (see BUILD.md)" >&2
  exit 2
}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

fetch() {
  local url=$1 digest=$2 file=$3
  curl --fail --silent --show-error --location --retry 3 --max-time 180 "$url" -o "$work/$file"
  printf '%s  %s\n' "$digest" "$work/$file" | sha256sum --check -
}

fetch https://github.com/Jake-Shadle/xwin/releases/download/0.10.0/xwin-0.10.0-x86_64-unknown-linux-musl.tar.gz \
  d870eb4b2f390878af6da1ccd3cf321d22fcb72720984853b4be732ae597fc88 xwin.tar.gz
tar -xzf "$work/xwin.tar.gz" --strip-components=1 -C "$work"
"$work/xwin" --accept-license --manifest toolchain/nexia/vs-channel.json \
  --sdk-version 10.0.26100 --http-retry 3 --timeout 120s --cache-dir "$work/cache" \
  splat --output toolchain/xwin-sdk

fetch https://api.nuget.org/v3-flatcontainer/microsoft.windows.wdk.x64/10.0.26100.6584/microsoft.windows.wdk.x64.10.0.26100.6584.nupkg \
  c393d03dfb640b5c92f546b32f6770ef68cd3aaf691956e7d66d8e2c28a1b55e wdk.zip
fetch https://download.visualstudio.microsoft.com/download/pr/45d3b8dd-bced-4b37-9974-142f748d710c/4aaf54db0bfc9435f7c3660e1a00237a4b556042bfeea64bde44c2e0194e6ee5/Microsoft.VC.14.44.17.14.CRT.Redist.X64.base.vsix \
  4aaf54db0bfc9435f7c3660e1a00237a4b556042bfeea64bde44c2e0194e6ee5 redist.zip
fetch https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.9.2607/dxc_2026_07_29.zip \
  a1dfb116ba3eeae6a1582291b53a8e7bf65ad760676bd3194685c8f7367cd241 dxc.zip

python3 - "$work" <<'PYEOF'
from pathlib import Path
from zipfile import ZipFile
import sys

work = Path(sys.argv[1])
wdk = Path("toolchain/wdk-inc")
vcrt = Path("corpus/redist/vcrt14")
dxc = Path("corpus/redist/dxc")
for directory in (wdk, vcrt, dxc):
    directory.mkdir(parents=True, exist_ok=True)

with ZipFile(work / "wdk.zip") as archive:
    for header in ("d3d10umddi.h", "d3dumddi.h"):
        (wdk / header).write_bytes(archive.read(f"c/Include/10.0.26100.0/um/{header}"))

dxc_runtime = ("msvcp140", "vcruntime140", "vcruntime140_1")
guest_runtime = dxc_runtime + ("msvcp140_1", "msvcp140_2", "msvcp140_atomic_wait", "msvcp140_codecvt_ids")
with ZipFile(work / "redist.zip") as archive:
    for name in guest_runtime:
        dll = f"{name}.dll"
        data = archive.read(f"Contents/VC/Redist/MSVC/14.44.35112/x64/Microsoft.VC143.CRT/{dll}")
        (vcrt / dll).write_bytes(data)
        if name in dxc_runtime:
            (dxc / dll).write_bytes(data)

with ZipFile(work / "dxc.zip") as archive:
    (dxc / "dxcompiler.dll").write_bytes(archive.read(r"bin\x64\dxcompiler.dll"))
    for notice in ("LICENSE-LLVM.txt", "LICENCE-MIT.txt", "LICENSE-MS.txt"):
        (dxc / notice).write_bytes(archive.read(notice))
PYEOF
