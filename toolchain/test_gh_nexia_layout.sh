#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
"${CXX:-g++}" -std=c++20 -Wall -Wextra -Werror -pedantic \
  "$repo/toolchain/test_gh_nexia_layout.cpp" -o "$work/layout"
"$work/layout"
python3 - "$repo/corpus/themes/nexia-console/theme.json" <<'PY'
import json
from pathlib import Path
import sys

theme = json.loads(Path(sys.argv[1]).read_text())
assert theme["id"] == theme["layout"] == "nexia-console"
colors = theme["colors"]

def luminance(color):
    value = bytes.fromhex(color.removeprefix("#"))
    channels = [c / 255.0 for c in value]
    linear = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in channels]
    return sum(channel * weight for channel, weight in zip(linear, (0.2126, 0.7152, 0.0722)))

for a, b in (("text", "panel"), ("textDim", "panel"), ("textDim", "panelAlt"),
             ("textOnSel", "selection"), ("textDimOnBg", "bg"), ("accent", "selection"),
             ("bg", "accent"), ("warn", "panel")):
    low, high = sorted((luminance(colors[a]), luminance(colors[b])))
    assert (high + 0.05) / (low + 0.05) >= 4.5, (a, b)
PY
echo "Nexia console wall geometry and palette contrast: passed"
