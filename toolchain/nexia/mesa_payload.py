"""Build the experimental x64 software GL libraries with their own static CRT."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "toolchain/nexia/mesa"
PROVIDER = ROOT / "src/loader/gl/provider"
SDK = ROOT / "toolchain/xwin-sdk"
VERSION = "24.3.4"
SHA256 = "e641ae27191d387599219694560d221b7feaa91c900bcec46bf444218ed66025"
LIBS = ("guest/nexiagl.dll", "guest/osmesa.dll")
NOTICES = ["Notices/Mesa-licensing.txt"] + [
    "Notices/Mesa-licenses/" + name for name in (
        "Apache-2.0", "BSL-1.0", "GPL-1.0-or-later", "GPL-2.0-only", "MIT",
        "SGI-B-2.0", "exceptions/Linux-Syscall-Note")]


def extract(archive, work):
    with archive.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != SHA256:
            raise ValueError("Unexpected Mesa source archive")
    with tarfile.open(archive) as tar:
        tar.extractall(work, filter="data")
    source = work / "source"
    (work / f"mesa-{VERSION}").rename(source)
    for patch in ("softpipe-no-rtasm.patch", "softpipe-store.patch", "clang-cl.patch", "sprites.patch",
                  "sprite-raster.patch"):
        subprocess.run(["git", "apply", "-"], cwd=source, check=True,
                       input=(BUILD / patch).read_text(encoding="utf-8").encode())
    gallium = source / "src/gallium"
    shutil.copyfile(BUILD / "sprite_exec.h", gallium / "auxiliary/tgsi/sprite_exec.h")
    shutil.copyfile(BUILD / "sprite_sample.h", gallium / "drivers/softpipe/sprite_sample.h")
    for name in ("sprite_rows.h", "sprite_raster.h"):
        shutil.copyfile(BUILD / name, gallium / "drivers/softpipe" / name)
    return source


def verify_imports(dll, imports):
    # The provider may use OSMesa. Both DLLs otherwise need only system API
    # contracts. In particular there must be no desktop or App VCLibs import.
    external = {name.lower() for name in imports if not name.lower().startswith("api-ms-win-core-")}
    expected = {"osmesa.dll"} if dll == "nexiagl.dll" else set()
    if not imports or external != expected:
        raise ValueError(f"Unexpected external imports for {dll}: {sorted(external)}")


def build(stage, work):
    archive = work / "mesa.tar.xz"
    subprocess.run(["curl", "--fail", "--silent", "--show-error", "--location",
                    "--retry", "3", "--max-time", "180", "--max-filesize", "33554432",
                    f"https://archive.mesa3d.org/mesa-{VERSION}.tar.xz", "-o", archive], check=True)
    src = extract(archive, work)
    tools = work / "tools"
    subprocess.run([sys.executable, "-m", "pip", "install", "--disable-pip-version-check",
                    "--require-hashes", "--only-binary=:all:", "--target", tools,
                    "-r", BUILD / "requirements.txt"], check=True)
    env = {**os.environ, "PYTHONPATH": str(tools), "PYTHONHASHSEED": "0",
           "PATH": str(tools / "bin") + os.pathsep + os.environ["PATH"]}

    def run(*args, **kwargs):
        subprocess.run(args, cwd=work, env=env, check=True, **kwargs)

    # Match the launcher SDK. Keep the Win32 API partition restricted to App
    # Container APIs. Mesa uses the standard library's environment declarations
    # for its option parser, supplied here by the statically linked CRT.
    includes = [f"/imsvc{SDK}/crt/include"] + [
        f"/imsvc{SDK}/sdk/include/10.0.26100/{part}" for part in ("ucrt", "um", "shared")]
    libs = [f"/libpath:{SDK}/{part}/x86_64" for part in ("crt/lib", "sdk/lib/um", "sdk/lib/ucrt")]
    common = ["--target=x86_64-pc-windows-msvc", "-fuse-ld=lld-link", *includes,
              "/DWINAPI_FAMILY=WINAPI_FAMILY_APP", "/Brepro", f"/clang:-ffile-prefix-map={work}/=./"]
    compiler = ["clang-cl", *common, "/D_CRT_USE_WINAPI_FAMILY_DESKTOP_APP"]
    linker = [*libs, "windowsapp.lib", "/Brepro"]
    (work / "cross.ini").write_text(f"""[binaries]
c = {compiler!r}
cpp = {compiler!r}
ar = 'llvm-lib'
[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
[properties]
needs_exe_wrapper = true
[built-in options]
c_link_args = {linker!r}
cpp_link_args = {linker!r}
""", encoding="utf-8")
    run("meson", "setup", "out", "source", "--cross-file", "cross.ini", "--wrap-mode=nodownload",
        "--buildtype=release", "-Db_vscrt=mt", "-Dgallium-drivers=softpipe", "-Dosmesa=true",
        "-Dopengl=true", "-Dllvm=disabled", "-Dplatforms=", "-Degl=disabled", "-Dglx=disabled",
        "-Dgbm=disabled", "-Dgles1=disabled", "-Dgles2=disabled", "-Dvulkan-drivers=",
        "-Dshared-glapi=disabled", "-Dgallium-d3d10umd=false", "-Dgallium-va=disabled",
        "-Dgallium-vdpau=disabled", "-Dxmlconfig=disabled", "-Dshader-cache=disabled",
        "-Dzstd=disabled", "-Dzlib=disabled", "-Dlibunwind=disabled", "-Dbuild-tests=false")
    target = Path("src/gallium/targets/osmesa")
    with (work / "compile.log").open("w+") as log:
        try:
            run("ninja", "-C", "out", "-j4", target / "osmesa.dll", stdout=log, stderr=subprocess.STDOUT)
        except subprocess.CalledProcessError:
            log.seek(0)
            for line in log:
                if "error" in line.lower() or line.startswith(("FAILED:", "ninja:")):
                    print(line[:500], file=sys.stderr)
            raise
    run(sys.executable, BUILD / "proc_catalog.py", src / "include/GL/glext.h", "nexia_gl_procs.inc")
    run("clang-cl", *common, "/std:c++17", "/EHsc", "/O2", "/MT", "/LD", "/DNOMINMAX",
        "/Isource/include", "/I.", f"/clang:-ffile-prefix-map={ROOT}/=./",
        PROVIDER / "osmesa_wgl.cpp", Path("out") / target / "osmesa.lib",
        "/Fe:nexiagl.dll", "/link", *linker, "/APPCONTAINER", f"/DEF:{PROVIDER}/nexiagl.def")
    shutil.copyfile(work / "out" / target / "osmesa.dll", work / "osmesa.dll")
    for dest in LIBS:
        name = Path(dest).name
        headers = subprocess.check_output(["llvm-readobj", "--file-headers", "--coff-imports",
                                           work / name], text=True)
        if "IMAGE_DLL_CHARACTERISTICS_APPCONTAINER" not in headers:
            raise ValueError(f"Missing AppContainer flag in {name}")
        verify_imports(name, re.findall(r"^\s*Name: (\S+)", headers, re.MULTILINE))
        shutil.copyfile(work / name, stage / dest)
    for dest in NOTICES:
        relative = dest.removeprefix("Notices/Mesa-licenses/")
        original = src / "docs/license.rst" if dest == NOTICES[0] else src / "licenses" / relative
        (stage / dest).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(original, stage / dest)
    print("Verified self-contained Nexia WGL provider and Mesa softpipe")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="nexia-mesa-") as directory:
        build(Path(sys.argv[1]).resolve(), Path(directory))
