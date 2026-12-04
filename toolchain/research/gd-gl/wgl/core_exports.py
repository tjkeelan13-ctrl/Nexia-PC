"""Generate the x64 guest's fixed OpenGL import ABI from the reviewed Mesa source."""
import argparse
from pathlib import Path
import re
import xml.etree.ElementTree as ET


# Only aliases for methods provided by the research WGL implementation belong here.
WGL = {
    "wglCreateContext", "wglDeleteContext", "wglGetCurrentContext", "wglGetCurrentDC",
    "wglGetProcAddress", "wglMakeCurrent", "wglShareLists",
}


def core_sources(mesa):
    xml = ET.parse(mesa / "src/mapi/glapi/registry/gl.xml")
    core = {command.attrib["name"] for feature in xml.findall("feature")
            if feature.get("api") == "gl" and feature.get("number") in ("1.0", "1.1")
            for command in feature.findall("require/command")}
    targets = mesa / "src/gallium/targets"
    osmesa = (targets / "osmesa/osmesa.def.in").read_text(encoding="utf-8")
    available = set(re.findall(r"^(gl[A-Z]\w*)@\d+\s*$", osmesa, re.MULTILINE))
    windows = (targets / "libgl-gdi/opengl32.def.in").read_text(encoding="utf-8")
    entries = re.findall(r"^((?:wgl|gl)[A-Z]\w*)@\d+\s+@(\d+)\s*$", windows, re.MULTILINE)
    ordinals = {name: int(ordinal) for name, ordinal in entries}
    if len(core) != 336 or not core <= available or not (core | WGL) <= ordinals.keys():
        raise ValueError("Incomplete OpenGL 1.1 contract in Mesa source")
    if len(ordinals) != len(entries) or len(set(ordinals.values())) != len(entries):
        raise ValueError("Conflicting Windows OpenGL export names or ordinals")
    return {name: ordinals[name] for name in sorted(core)}, ordinals


def definition(mesa, library="opengl32", core_only=False):
    core, ordinals = core_sources(mesa)
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", library):
        raise ValueError("Expected a DLL basename")
    lines = [f"LIBRARY {library}", "EXPORTS"]
    for name, ordinal in core.items():
        lines.append(f"    {name}=osmesa.{name} @{ordinal}")
    if not core_only:
        for name in sorted(WGL):
            lines.append(f"    {name}=NexiaWgl{name[3:]} @{ordinals[name]}")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mesa", type=Path, help="extracted Mesa 24.3.4 source root")
    parser.add_argument("output", type=Path)
    parser.add_argument("--core-only", action="store_true", help="omit the WGL implementation for the import ABI test")
    parser.add_argument("--library", default="opengl32")
    args = parser.parse_args()
    args.output.write_text(definition(args.mesa, args.library, args.core_only), encoding="ascii")
