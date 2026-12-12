"""Stage only pinned redistributable files from Nexia's signed console probe."""
import hashlib
import io
from pathlib import Path
import sys
import time
import urllib.request
import zipfile

BASE = "https://github.com/tjkeelan13-ctrl/Nexia-PC/releases/download/nexia-gl-test-v1.0.16.1/"
PROBE = ("Nexia-PC-OpenGL-Test-1.0.16.1-x64.msix",
         "95d9ef41c9be2e07953efa37b0e8a5e3faacf896636fee03c304ae02ba4bcac7")
FRAMEWORK = ("Microsoft.VCLibs.x64.14.00.appx",
             "9c17b521f9d690a1f504da5108ed6eec5669eb3a8fd1331eef43e40d84e74283")
LIBS = {"guest/nexiagl.dll": "50d899c5e4a5b675d6806a4e57e8867da273ca8797f818f8033c2b21f8dd7e9e",
        "guest/osmesa.dll": "17ce9aa8044fca3657705de67a5fec488d2038bbad7d1def8b7542ac5e973a23"}
NOTICES = ["Notices/Mesa-licensing.txt"] + [
    "Notices/Mesa-licenses/" + name for name in (
        "Apache-2.0", "BSL-1.0", "GPL-1.0-or-later", "GPL-2.0-only", "MIT",
        "SGI-B-2.0", "exceptions/Linux-Syscall-Note")]
LIMIT = 4 * 1024 * 1024


def archive(release, local=None):
    name, expected = release
    if local is None:
        for attempt in range(3):
            try:
                with urllib.request.urlopen(BASE + name, timeout=60) as stream:
                    data = stream.read(LIMIT + 1)
                break
            except OSError:
                if attempt == 2:
                    raise
                time.sleep(3 * (attempt + 1))
    else:
        with local.open("rb") as stream:
            data = stream.read(LIMIT + 1)
    if len(data) > LIMIT or hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f"unexpected size or SHA-256 for {name}")
    return zipfile.ZipFile(io.BytesIO(data))


def stage(directory, local=None):
    with archive(PROBE, local) as package:
        for dest, source in {"guest/nexiagl.dll": "opengl32.dll",
                             "guest/osmesa.dll": "osmesa.dll",
                             **{path: path for path in NOTICES}}.items():
            data = package.read(source)
            if dest in LIBS and hashlib.sha256(data).hexdigest() != LIBS[dest]:
                raise ValueError(f"unexpected library {source}")
            path = directory / dest
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)


def test_framework(directory):
    # Only for the desktop CI process, never part of the distributed MSIX.
    with archive(FRAMEWORK) as package:
        for name in ("msvcp140_app.dll", "vcruntime140_app.dll", "vcruntime140_1_app.dll"):
            (directory / name).write_bytes(package.read(name))


if __name__ == "__main__":
    if sys.argv[1:] == ["--test-framework"]:
        test_framework(Path.cwd())
    elif len(sys.argv) == 2:
        stage(Path(sys.argv[1]))
    else:
        sys.exit("expected a staging directory or --test-framework")
