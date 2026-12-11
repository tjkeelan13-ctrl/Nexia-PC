"""Link an actual Windows GL 1.1 client and run it against the source-built renderer."""
import argparse
from pathlib import Path
from shutil import copyfile
import subprocess
import tempfile

from core_exports import core_sources


def check(mesa, app):
    source = Path(__file__).resolve().with_name("core_imports_probe.cpp")
    # Use a distinct DLL basename to prevent the desktop system OpenGL32 from
    # satisfying static imports. The provider binary under test is unmodified.
    with tempfile.TemporaryDirectory(dir=app) as scratch:
        out = Path(scratch)
        def run(*args):
            subprocess.run([str(arg) for arg in args], cwd=out, check=True, timeout=60)
        core, _ = core_sources(mesa)
        (out / "core_names.inc").write_text(
            "".join(f'{{"{name}", {ordinal}}},\n' for name, ordinal in core.items()), encoding="ascii")
        # Exercise the exact provider binary built above. Its test-only basename
        # also keeps ordinary EXE imports off the desktop system implementation.
        copyfile(app / "opengl32.dll", out / "nexiaglabi.dll")
        imports = "LIBRARY nexiaglabi.dll\nEXPORTS\n" + "".join(
            f"    {name} @{ordinal}\n" for name, ordinal in core.items())
        (out / "imports.def").write_text(imports, encoding="ascii")
        run("lib", "/nologo", "/machine:x64", "/def:imports.def", "/out:nexiaglabi.lib")
        run("cl", "/nologo", "/std:c++17", "/EHsc", "/MT", f"/I{mesa/'include'}", f"/I{out}",
            source, "nexiaglabi.lib", "kernel32.lib", "/Fe:core_imports_probe.exe")
        # Keep dependencies beside the probe. On Windows, the application
        # directory is searched before system paths and the working directory.
        copyfile(app / "osmesa.dll", out / "osmesa.dll")
        run(out / "core_imports_probe.exe")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mesa", type=Path)
    parser.add_argument("app", type=Path, help="native Windows app staging directory with osmesa.dll")
    opts = parser.parse_args()
    check(opts.mesa.resolve(), opts.app.resolve())
