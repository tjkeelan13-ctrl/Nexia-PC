"""Assign numeric diagnostics IDs from the pinned Windows SDK's x64 import libraries."""
import argparse
import hashlib
from pathlib import Path
import re
import struct

# Each archive may contribute names only from the specified import descriptor.
# These names come from the SDK, never from a guest executable or a process dump.
ARCHIVES = {name: name + ".dll" for name in """
    advapi32 avrt bcrypt comctl32 comdlg32 crypt32 d3d9 d3d11 d3d12 dbghelp
    dinput8 dwmapi dwrite dxgi gdi32 hid imm32 iphlpapi kernel32 mpr ntdll
    ole32 oleaut32 opengl32 psapi rpcrt4 secur32 setupapi shell32 shlwapi
    user32 uxtheme version winhttp wininet winmm ws2_32 wtsapi32 xinput9_1_0
""".split()}
ARCHIVES["d3dcompiler"] = "d3dcompiler_47.dll"

HEADER = b"NexiaSdkImports/1\n"
MAX_IDS = 65535
MAX_BYTES = 2 * 1024 * 1024
PINNED_SHA256 = "53b4c2f2ac04415f65582859d2fe457de62c54595a02cab2a4a8d126d89f2ee6"
EXPORT_NAME = re.compile(rb"[A-Za-z][A-Za-z0-9_]{0,127}")
SHORT_IMPORT_HEADER = struct.Struct("<HHHHIIHH")


def archive_members(archive):
    """Read the fixed 60-byte headers in a Microsoft COFF archive."""
    if not archive.startswith(b"!<arch>\n"):
        raise ValueError("invalid import archive signature")
    offset = 8
    while offset < len(archive):
        header = archive[offset:offset + 60]
        if len(header) != 60 or header[58:] != b"`\n" or not header[48:58].strip().isdigit():
            raise ValueError("invalid import archive member header")
        size = int(header[48:58])
        start = offset + 60
        end = start + size
        offset = end + (size & 1)
        if offset > len(archive):
            raise ValueError("truncated import archive member")
        yield archive[start:end]


def named_imports(archive, dll):
    # IMAGE_IMPORT_OBJECT_HEADER (PE/COFF). Only an exact IMPORT_OBJECT_NAME
    # refers to the unmodified symbol. Ordinals, aliases and decorations do
    # not establish an exact public name and must never receive a report ID.
    for body in archive_members(archive):
        if not body.startswith(b"\0\0\xff\xff") or len(body) < SHORT_IMPORT_HEADER.size:
            continue
        _, _, version, machine, _, size, _, flags = SHORT_IMPORT_HEADER.unpack_from(body)
        if version != 0 or machine != 0x8664 or flags not in (4, 5, 6):
            continue
        payload = body[SHORT_IMPORT_HEADER.size:]
        if len(payload) != size or not payload.endswith(b"\0"):
            raise ValueError("invalid named import record")
        fields = payload[:-1].split(b"\0")
        if len(fields) != 2:
            raise ValueError("unexpected named import fields")
        name, provider = fields
        if provider.lower() == dll and EXPORT_NAME.fullmatch(name):
            yield dll + b"!" + name


def encode(entries):
    rows = sorted(set(entries))
    if not rows or len(rows) > MAX_IDS:
        raise ValueError("invalid number of named SDK imports")
    result = HEADER + b"\n".join(rows) + b"\n"
    if len(result) > MAX_BYTES:
        raise ValueError("named import index exceeds its size limit")
    return result


def verify(data):
    # The Windows signing runner has no import libraries installed by xwin.
    # Pin the derived table so signing independently checks names AND ordinals.
    if len(data) > MAX_BYTES or hashlib.sha256(data).hexdigest() != PINNED_SHA256:
        raise ValueError("named import index differs from the pinned Windows SDK")


def build(libdir):
    entries = set()
    for library, dll in ARCHIVES.items():
        records = named_imports((libdir / (library + ".lib")).read_bytes(), dll.encode("ascii"))
        entries.update(records)
    return encode(entries)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("libdir", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    table = build(args.libdir)
    verify(table)
    args.output.write_bytes(table)
