#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"${CXX:-g++}" -std=c++20 -O1 -g -Wall -Wextra -Werror -pthread \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I src/loader toolchain/test_gh_diagnostics.cpp -o "$work/test"
"$work/test" "$work/empty.zip" "$work/recorded.zip"

python3 - "$work" <<'PY'
import json
import sys
from pathlib import Path
from zipfile import ZIP_STORED, ZipFile

groups = {
    "crash": ["guest_crash"],
    "missing_api": ["stub_called_first_seen"],
    "input": ["pointer_setup_failed", "input_handlers_failed", "saved_profile_unavailable"],
    "memory": ["spill_open_failed", "stub_allocation_failed"],
    "gpu": ["graphics_init_failed", "device_removed"],
    "configuration": ["invalid_numeric_setting", "title_config_rejected"],
    "compatibility": ["dataset_unavailable", "launch_refused", "launch_failed"],
}

for name, package_version, recorded in [
    ("empty.zip", None, False), ("recorded.zip", "1.2.3.4", True),
]:
    path = Path(sys.argv[1]) / name
    assert path.stat().st_size < 4096
    with ZipFile(path) as archive:
        assert archive.comment == b""
        assert archive.namelist() == ["diagnostics.json"]
        entry = archive.getinfo("diagnostics.json")
        assert entry.date_time == (1980, 1, 1, 0, 0, 0)
        assert entry.compress_type == ZIP_STORED
        assert entry.extra == b""
        assert entry.comment == b""
        assert archive.testzip() is None
        document = json.loads(archive.read(entry))
    assert document == {
        "schema": "nexia.diagnostics/1",
        "scope": "process",
        "package_version": package_version,
        "counts": [
            {"category": category, "cause": cause,
             "count": 0 if not recorded else 2001 if cause == "device_removed" else 1}
            for category, causes in groups.items()
            for cause in causes
        ],
    }
print("Diagnostics ZIP, fixed fields, and concurrent counters verified")
PY
