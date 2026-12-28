"""Constrain Mesa's dynamically allocated proc addresses to real desktop GL features."""
import argparse
from pathlib import Path
import re

CORE = Path(__file__).resolve().parents[3] / "corpus/shims/opengl32_11.def"


def generate(header, output):
    # glext.h starts after the Windows 1.1 API. Some engines resolve the
    # initial version/extension queries via WGL too. Accept exactly the same
    # names that are already forwarded to Mesa by the packaged proxy.
    core = re.findall(r"^\s*(gl\w+)=osmesa\.\1\s*$", CORE.read_text(encoding="ascii"), re.M)
    if len(set(core)) != 336 or not {"glGetString", "glGetIntegerv", "glClear"}.issubset(core):
        raise ValueError("Unexpected proxy OpenGL 1.1 export list")
    entries = [(fn, 11, "") for fn in core]
    feature = None
    for line in header.read_text(encoding="utf-8").splitlines():
        start = re.fullmatch(r"#ifndef (GL_\w+)", line)
        if start:
            feature = start[1]
        if feature:
            func = re.match(r"GLAPI\s+.*?\bAPIENTRY\s+(gl\w+)\s*\(", line)
            if func:
                version = re.fullmatch(r"GL_VERSION_(\d+)_(\d+)", feature)
                major_minor = 10 * int(version[1]) + int(version[2]) if version else 0
                entries.append((func[1], major_minor, "" if version else feature))
            if line == f"#endif /* {feature} */":
                feature = None
    if not {("glCreateShader", 20, ""), ("glGetStringi", 30, ""),
            ("glActiveTextureARB", 0, "GL_ARB_multitexture")}.issubset(entries):
        raise ValueError("Unexpected Mesa desktop glext.h format")
    with output.open("w", encoding="ascii", newline="\n") as stream:
        for name, version, ext in sorted(set(entries)):
            stream.write(f'    {{"{name}", {version}, "{ext}"}},\n')


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("header", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    generate(args.header, args.output)
