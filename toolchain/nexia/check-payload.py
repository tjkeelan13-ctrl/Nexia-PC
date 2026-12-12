#!/usr/bin/env python3
"""Check the v0.1 payload before packing and after unpacking the signed MSIX."""

import argparse
import filecmp
import hashlib
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET

import mesa_payload
import product_brand
import sdk_imports


ROOT = Path(__file__).resolve().parents[2]
NS = "{http://schemas.microsoft.com/appx/manifest/foundation/windows10}"
GENERATED = {"AppxBlockMap.xml", "AppxSignature.p7x", "[Content_Types].xml",
             "AppxMetadata/CodeIntegrity.cat"}


def files(directory):
    entries = {}
    for path in directory.rglob("*"):
        if path.is_symlink():
            raise ValueError(f"symbolic link in payload: {path}")
        if path.is_file():
            relative = path.relative_to(directory).as_posix()
            entries[relative] = path
    if len(entries) != len({relative.casefold() for relative in entries}):
        raise ValueError("case-insensitive duplicate paths in payload")
    return entries


def check_inventory(actual, expected, optional=frozenset()):
    missing = expected - actual.keys()
    unexpected = actual.keys() - expected - optional
    if missing or unexpected:
        raise ValueError(f"missing files: {sorted(missing)}; unexpected files: {sorted(unexpected)}")
    for name, path in actual.items():
        if not path.stat().st_size:
            raise ValueError(f"empty package file: {name}")


def check_machine(path, machine):
    with path.open("rb") as binary:
        if binary.read(2) != b"MZ":
            raise ValueError(f"missing DOS header in {path}")
        binary.seek(0x3C)
        offset, = struct.unpack("<I", binary.read(4))
        binary.seek(offset)
        if binary.read(6) != b"PE\0\0" + struct.pack("<H", machine):
            raise ValueError(f"wrong PE architecture in {path}")


def verify(stage, version, unpacked, profile):
    source_files = {
        "LICENSE": ROOT / "LICENSE",
        "THIRD-PARTY-NOTICES.md": ROOT / "THIRD-PARTY-NOTICES.md",
        "guest/compat.json": ROOT / "corpus/compat/compat.json",
        "guest/web/console.html": ROOT / "corpus/web/console.html",
        "guest/seed/GhostOfTsushima/hive.txt": ROOT / "corpus/seed/GhostOfTsushima/hive.txt",
    }
    for destination, directory, pattern in (
        ("Assets", ROOT / "src/host" / ("NexiaAssets" if profile == "steam-library" else "Assets"), "*.png"),
        ("themes", ROOT / "corpus/themes", "*/theme.json"),
        ("guest/titles", ROOT / "corpus/titles", "*.ghtitle.json"),
    ):
        for path in directory.glob(pattern):
            if destination == "themes" and path.parent.name == "nexia-console" and profile == "baseline":
                continue
            source_files[f"{destination}/{path.relative_to(directory).as_posix()}"] = path

    if profile == "steam-library":
        for name, dimensions in (("dashboard-atlas.png", (1440, 1482)), ("my-games.png", (1536, 1024))):
            path = Path("themes/nexia-console") / name
            source = ROOT / "corpus" / path
            with source.open("rb") as image:
                header = image.read(24)
            if (len(header) != 24 or header[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" or
                    struct.unpack(">II", header[16:]) != dimensions):
                raise ValueError(f"unexpected dimensions or format for native dashboard artwork: {path}")
            source_files[path.as_posix()] = source

    vc = {"msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll",
          "msvcp140_codecvt_ids.dll", "vcruntime140.dll", "vcruntime140_1.dll"}
    dxc = {"dxcompiler.dll", "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll",
           "LICENSE-LLVM.txt", "LICENCE-MIT.txt", "LICENSE-MS.txt"}
    apisets = (ROOT / "corpus/x86sys/ucrt/apisets.txt").read_text(encoding="utf-8")
    x86 = {"msvcrt.dll", "ucrtbase.dll", *re.findall(r"^\[([^\]]+)\]", apisets, re.M)}
    expected = {
        "AppxManifest.xml", "p0_spike_host.exe", *source_files,
        "guest/steam_api64.dll", "guest/opengl32.dll", "guest/ghwmm.dll",
        "guest/seed/GhostOfTsushima/localstate/ghprogramdata/Sony Interactive Entertainment Inc/"
        "PSPC_SDK/S22/2.50.00.10/tbs.dll",
        *(f"guest/ghtls{n}.dll" for n in range(16)),
        *(f"guest/{directory}/{dll}" for directory in ("vcrt", "vcrt14") for dll in vc),
        *(f"guest/dxc/{name}" for name in dxc),
        *(f"guest/x86/{name}" for name in x86),
    }
    if profile == "steam-library":
        expected.update(mesa_payload.LIBS)
        expected.update(mesa_payload.NOTICES)
        expected.update(("launcher-sites.txt", "sdk-imports.txt", "addons/steam/addon.dll", "addons/steam/steam_api64.dll", "addons/steam/LICENSE-zlib.txt"))
    if unpacked:
        expected.add("resources.pri")
    staged = files(stage)
    check_inventory(staged, expected)
    if profile == "steam-library":
        for name, digest in mesa_payload.LIBS.items():
            if hashlib.sha256(staged[name].read_bytes()).hexdigest() != digest:
                raise ValueError(f"unexpected Mesa library: {name}")
        index = staged["sdk-imports.txt"]
        if index.stat().st_size > sdk_imports.MAX_BYTES:
            raise ValueError("oversized SDK import index")
        sdk_imports.verify(index.read_bytes())
        license_hash = hashlib.sha256(staged["addons/steam/LICENSE-zlib.txt"].read_bytes()).hexdigest()
        if license_hash != "845efc77857d485d91fb3e0b884aaa929368c717ae8186b66fe1ed2495753243":
            raise ValueError("Steam add-on licence differs from the pinned zlib release")
    manifest = ET.parse(staged["AppxManifest.xml"])
    identity = manifest.find(f"{NS}Identity")
    family = manifest.find(f"{NS}Dependencies/{NS}TargetDeviceFamily")
    frameworks = manifest.findall(f"{NS}Dependencies/{NS}PackageDependency")
    if [node.attrib for node in frameworks] != ([product_brand.VCLIBS] if profile == "steam-library" else []):
        raise ValueError("unexpected framework dependency")
    app = manifest.find(f"{NS}Applications/{NS}Application")
    if identity is None or identity.attrib != {
        "Name": "Greenhouse.Launcher", "Publisher": "CN=Greenhouse",
        "ProcessorArchitecture": "x64", "Version": version,
    } or family is None or family.get("Name") != "Windows.Xbox" or app is None or app.attrib != {
        "Id": "App", "Executable": "p0_spike_host.exe", "EntryPoint": "Greenhouse.Launcher.App",
    }:
        raise ValueError("unexpected launcher identity, Xbox target, or entry point")
    properties = manifest.find(f"{NS}Properties")
    tile = app.find(f"{{{product_brand.UAP}}}VisualElements")
    brand = "Nexia PC" if profile == "steam-library" else "Greenhouse Launcher"
    publisher = "Nexia PC" if profile == "steam-library" else "Greenhouse"
    if (properties is None or properties.findtext(f"{NS}DisplayName") != brand or
            properties.findtext(f"{NS}PublisherDisplayName") != publisher or
            tile is None or tile.get("DisplayName") != brand):
        raise ValueError(f"unexpected launcher display name for {profile}")
    for relative, original in source_files.items():
        if relative == "guest/web/console.html" and profile == "steam-library":
            if staged[relative].read_bytes() != product_brand.web_page(original):
                raise ValueError(f"incorrect console management page: {relative}")
            continue
        if not filecmp.cmp(staged[relative], original, shallow=False):
            raise ValueError(f"staged file differs from source: {relative}")
    for relative, path in staged.items():
        if relative.endswith((".exe", ".dll")):
            check_machine(path, 0x014C if relative.startswith("guest/x86/") else 0x8664)
    if unpacked:
        extracted = files(unpacked)
        check_inventory(extracted, expected, GENERATED)
        for relative in expected:
            if not filecmp.cmp(staged[relative], extracted[relative], shallow=False):
                raise ValueError(f"packed bytes differ from staged payload: {relative}")
    print(f"Verified {len(expected)} launcher payload files for {version}")
    return staged


def payload_checksums(staged):
    lines = []
    for name, path in sorted(staged.items()):
        with path.open("rb") as payload:
            digest = hashlib.file_digest(payload, "sha256").hexdigest()
        lines.append(f"{digest}  {name}\n")
    return "".join(lines).encode("utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path)
    parser.add_argument("version")
    parser.add_argument("--profile", choices=("baseline", "steam-library"), default="baseline")
    parser.add_argument("--compare", type=Path, metavar="UNPACKED_MSIX")
    inventory = parser.add_mutually_exclusive_group()
    inventory.add_argument("--write-sha256", type=Path, metavar="FILE")
    inventory.add_argument("--verify-sha256", type=Path, metavar="FILE")
    args = parser.parse_args()
    try:
        staged = verify(args.stage, args.version, args.compare, args.profile)
        if args.write_sha256:
            with args.write_sha256.open("xb") as output:
                output.write(payload_checksums(staged))
        if args.verify_sha256:
            if args.verify_sha256.read_bytes() != payload_checksums(staged):
                raise ValueError("staged payload differs from the SHA-256 inventory")
            print("Verified staged payload SHA-256 inventory")
    except (OSError, ValueError, struct.error, ET.ParseError) as error:
        parser.exit(1, f"{error}\n")
