"""Link an actual Windows GL 1.1 client and run it against the source-built renderer."""
import argparse
from pathlib import Path
from shutil import copyfile
import subprocess
import tempfile

from core_exports import core_sources, definition


def check(mesa, app):
    source = Path(__file__).resolve().with_name("core_imports_probe.cpp")
    # Use a distinct DLL basename to prevent the desktop system OpenGL32 from
    # satisfying test imports. The same forwarder generator builds the guest DLL.
    with tempfile.TemporaryDirectory(dir=app) as scratch:
        out = Path(scratch)
        def run(*args):
            subprocess.run([str(arg) for arg in args], cwd=out, check=True, timeout=60)
        (out / "core.def").write_text(definition(mesa, "nexiaglabi", core_only=True), encoding="ascii")
        core, _ = core_sources(mesa)
        (out / "core_names.inc").write_text(
            "".join(f'{{"{name}", {ordinal}}},\n' for name, ordinal in core.items()), encoding="ascii")
        # LINK treats a .def without an object as an import-library-only job.
        (out / "empty.c").write_text("int nexia_core_export_image;\n", encoding="ascii")
        run("cl", "/nologo", "/c", "/Zl", "empty.c")
        run("link", "/nologo", "/dll", "/nodefaultlib", "/noentry", "/machine:x64", "/def:core.def",
            "empty.obj", "/out:nexiaglabi.dll", "/implib:nexiaglabi.lib")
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
