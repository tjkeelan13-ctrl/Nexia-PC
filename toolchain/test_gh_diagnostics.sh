#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"${CXX:-g++}" -std=c++20 -O1 -g -Wall -Wextra -Werror -pthread \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I src/loader toolchain/test_gh_diagnostics.cpp -o "$work/test"
"$work/test" "$work/empty.zip" "$work/recorded.zip" "$work/batch.zip"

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
    "download": ["metadata_failed", "files_incomplete", "storage_full", "marker_failed", "provider_failed"],
}

for name, package_version, recorded, history in [
    ("empty.zip", None, False, False), ("recorded.zip", "1.2.3.4", True, False),
    ("batch.zip", "1.2.3.4", True, True),
]:
    path = Path(sys.argv[1]) / name
    assert path.stat().st_size < (16384 if history else 4096)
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
    expected = {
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
    if history:
        expected["previous_processes"] = [
            {"counts": [
                {"category": category, "cause": cause,
                 "count": ordinal if cause == "guest_crash"
                 else 1000000 if ordinal == 12 and cause == "stub_called_first_seen" else 0}
                for category, causes in groups.items()
                for cause in causes
            ]}
            for ordinal in [4, 5, 6, 7, 8, 9, 10, 12]
        ]
    assert document == expected
print("Diagnostics ZIP, fixed fields, concurrent counts, and bounded history verified")
PY
