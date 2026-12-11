"""Build the historical OSMesa frontend, only its softpipe driver, and its fixture."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from urllib.request import urlopen

VERSION = "24.3.4"
ARCHIVE_HASH = "e641ae27191d387599219694560d221b7feaa91c900bcec46bf444218ed66025"
ROOT = Path(__file__).resolve().parent


def run(*args, **kwargs):
    subprocess.run([str(x) for x in args], check=True, **kwargs)


def build(directory, app):
    if directory.exists():
        raise ValueError("Use a fresh output directory")
    directory.mkdir(parents=True)
    archive = directory / "mesa.tar.xz"
    with urlopen(f"https://archive.mesa3d.org/mesa-{VERSION}.tar.xz", timeout=120) as stream:
        with archive.open("wb") as dest:
            shutil.copyfileobj(stream, dest)
    with archive.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != ARCHIVE_HASH:
            raise ValueError("Unexpected source archive")
    with tarfile.open(archive) as tar:
        tar.extractall(directory, filter="data")
    src, out = directory / f"mesa-{VERSION}", directory / "out"
    flags = ["-Dgallium-drivers=softpipe", "-Dosmesa=true", "-Dopengl=true", "-Dllvm=disabled",
             "-Dplatforms=", "-Degl=disabled", "-Dglx=disabled", "-Dgbm=disabled",
             "-Dgles1=disabled", "-Dgles2=disabled", "-Dvulkan-drivers=", "-Dshared-glapi=disabled",
             "-Dgallium-d3d10umd=false", "-Dgallium-va=disabled", "-Dgallium-vdpau=disabled",
             "-Dxmlconfig=disabled", "-Dshader-cache=disabled", "-Dzstd=disabled", "-Dzlib=disabled",
             "-Dlibunwind=disabled", "-Dbuild-tests=false"]
    # Gallium has a separate runtime assembler for vertex-format conversion even
    # with LLVM disabled. Use its existing generic converter on all proof targets.
    patches = ["softpipe-no-rtasm.patch"]
    if app:
        patches.append("softpipe-store.patch")
    for name in patches:
        # The source archive uses LF even when Git checked out our patch with CRLF.
        patch = (ROOT / name).read_text(encoding="utf-8")
        run("git", "apply", "-", cwd=src, input=patch.encode("utf-8"))
    if app:
        flags.extend(["-Dc_args=/DWINAPI_FAMILY=WINAPI_FAMILY_APP",
                      "-Dcpp_args=/DWINAPI_FAMILY=WINAPI_FAMILY_APP",
                      "-Dc_link_args=windowsapp.lib", "-Dcpp_link_args=windowsapp.lib"])
    run("meson", "setup", out, src, "--wrap-mode=nodownload", "--buildtype=release", *flags)
    # Collect independent source compatibility errors in one Store qualification.
    keep_going = ["--ninja-args=-k0"] if app else []
    run("meson", "compile", "-C", out, "-j", "4", *keep_going, "osmesa" if os.name == "nt" else "OSMesa")
    target = out / "src/gallium/targets/osmesa"
    if os.name == "nt":
        lib = next(target.glob("*.lib"))
        appdir = directory / "app"
        appdir.mkdir()
        shutil.copy2(next(target.glob("*.dll")), appdir)
        run(sys.executable, ROOT/"provider/build_provider.py", src, target, appdir, *(["--app"] if app else []))
        flags = ["/nologo", "/std:c++20", "/EHsc", f"/I{src/'include'}", "/MD", ROOT/"osmesa_probe.cpp", lib]
        if app:
            # Ship only bytecode compiled from our one-word compute test.
            dxc = Path(os.environ["ProgramFiles(x86)"]) / "Windows Kits/10/bin/10.0.26100.0/x64/dxc.exe"
            run(dxc, "-T", "cs_6_0", "-E", "main", "-force-rootsig-ver", "rootsig_1_0",
                "-Fh", directory/"dxil_marker_bytes.h", "-Vn", "nexiaDxilMarker", ROOT/"presentation/dxil_marker.hlsl")
            run("cl", *flags, f"/I{directory}", "/DWINAPI_FAMILY=WINAPI_FAMILY_APP", "/DNEXIA_UWP_GL_PROBE",
                ROOT/"softpipe_app.cpp", ROOT/"provider/store_client.cpp", f"/Fe:{appdir/'probe.exe'}", "/link", "/APPCONTAINER",
                "/SUBSYSTEM:WINDOWS", "windowsapp.lib", "d3d11.lib", "d3d12.lib", "dxgi.lib",
                "d2d1.lib", "dwrite.lib", "windowscodecs.lib", cwd=directory)
        else:
            run("cl", *flags, f"/Fe:{appdir/'probe.exe'}", cwd=directory)
            frame = appdir / "frame-16x16.rgba"
            run(appdir/"probe.exe", frame, cwd=appdir)
            upload = appdir / "d3d11_upload_probe.exe"
            run("cl", "/nologo", "/std:c++20", "/EHsc", ROOT/"d3d11_upload_probe.cpp",
                f"/Fe:{upload}", "/link", "d3d11.lib", cwd=directory)
            run(upload, frame, cwd=appdir)
            glfw = directory / "glfw"
            run("cmake", "-S", ROOT/"wgl", "-B", glfw, "-A", "x64",
                f"-DNEXIA_MESA_PROVIDER={appdir/'opengl32.dll'}")
            run("cmake", "--build", glfw, "--config", "Release", "--target", "mesa_glfw_client")
            run("ctest", "--test-dir", glfw, "-C", "Release", "-R", "^glfw_uses_nexia_mesa$", "--output-on-failure")
            run(sys.executable, ROOT/'wgl/test_core_exports.py', src, appdir)
            routing = directory / "routing"
            run("cmake", "-S", ROOT/"routing", "-B", routing, "-A", "x64")
            run("cmake", "--build", routing, "--config", "Release")
            run("ctest", "--test-dir", routing, "-C", "Release", "--output-on-failure")
    else:
        hud_test = directory / "hud_pixels"
        run("c++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
            ROOT/"hardware/test_hud_pixels.cpp", "-o", hud_test)
        run(hud_test)
        run("c++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", f"-I{src/'include'}",
            ROOT/"osmesa_probe.cpp", f"-L{target}", "-lOSMesa", f"-Wl,-rpath,{target}", "-o", directory/"probe")
        run(directory/"probe")
        run(sys.executable, ROOT/"provider/build_provider.py", src, target, directory/"provider-test")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    parser.add_argument("--app", action="store_true")
    args = parser.parse_args()
    build(args.directory.resolve(), args.app)
