"""Build the game-facing provider against an existing pinned OSMesa build and test it."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent


def run(*args, cwd=None, env=None):
    subprocess.run([str(x) for x in args], check=True, cwd=cwd, env=env)


def build(src, mesa, output, app):
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="nexia-wgl-") as directory:
        work = Path(directory)
        run(sys.executable, ROOT / "proc_catalog.py", src / "include/GL/glext.h", work / "nexia_gl_procs.inc")
        if os.name == "nt":
            definition = work / "opengl32.def"
            run(sys.executable, ROOT.parent / "wgl/core_exports.py", src, definition)
            flags = ["/nologo", "/std:c++17", "/EHsc", "/O2", "/MD", "/DNOMINMAX",
                     f"/I{src / 'include'}", f"/I{work}"]
            if app:
                flags.append("/DWINAPI_FAMILY=WINAPI_FAMILY_APP")
            lib = mesa / "osmesa.lib"
            provider = output / "opengl32.dll"
            link = ["/APPCONTAINER", "windowsapp.lib"] if app else []
            run("cl", *flags, "/LD", ROOT / "osmesa_wgl.cpp", lib, f"/Fe:{provider}", "/link",
                f"/DEF:{definition}", f"/IMPLIB:{work / 'opengl32.lib'}", *link, cwd=work)
            if app:
                return
            probe = work / "provider_probe.exe"
            # The probe obtains all guest functions from the DLL under test. No system
            # OpenGL import library or direct OSMesa link may satisfy its GL calls.
            run("cl", *flags, ROOT / "provider_probe.cpp", f"/Fe:{probe}", cwd=work)
            run(probe, provider, cwd=output, env={**os.environ, "GALLIUM_DRIVER": "softpipe"})
        else:
            if app:
                raise ValueError("--app requires the Windows Store compiler environment")
            probe = work / "provider_probe"
            run("c++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-pthread",
                f"-I{src / 'include'}", f"-I{work}", ROOT / "osmesa_wgl.cpp", ROOT / "provider_probe.cpp",
                f"-L{mesa}", "-lOSMesa", f"-Wl,-rpath,{mesa}", "-o", probe)
            run(probe, env={**os.environ, "GALLIUM_DRIVER": "softpipe"})


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("mesa_source", type=Path)
    p.add_argument("mesa_target", type=Path)
    p.add_argument("output", type=Path, help="on Windows this directory must already contain osmesa.dll")
    p.add_argument("--app", action="store_true")
    args = p.parse_args()
    build(args.mesa_source.resolve(), args.mesa_target.resolve(), args.output.resolve(), args.app)
