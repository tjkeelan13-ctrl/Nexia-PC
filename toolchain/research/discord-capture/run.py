"""Build the current launcher's GhSnapMaybe into a synthetic D3D11 host test."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, default=ROOT / "toolchain/xwin-sdk",
                        help="cross-compile SDK root on Linux")
    parser.add_argument("--sdk-version", default="10.0.26100", help="SDK include version on Linux")
    args = parser.parse_args()
    native = os.name == "nt"
    compiler = "cl" if native else "clang-cl"
    if not shutil.which(compiler):
        parser.error(f"{compiler} must be available on PATH")
    wine = os.environ.get("WINE", "wine")
    if not native and not shutil.which(wine):
        parser.error("wine must be available on PATH or specified in WINE")

    # The loader keeps its file-scope closing brace in column one. Compile the
    # actual function each run so a later change is exercised by this fixture.
    loader = (ROOT / "src/loader/guest_loader.cpp").read_text(encoding="utf-8")
    matches = re.findall(r"^static void GhSnapMaybe\(ID3D11Resource\* bb\)\n\{.*?^\}$",
                         loader, re.MULTILINE | re.DOTALL)
    if len(matches) != 1:
        parser.error("expected one GhSnapMaybe definition; check the fixture against this checkout")
    with tempfile.TemporaryDirectory(prefix="nexia-pixel-test-") as temp:
        work = Path(temp)
        (work / "snapshot_under_test.inc").write_text(matches[0] + "\n", encoding="utf-8")
        shutil.copyfile(HERE / "pixel_fixture.cpp", work / "pixel_fixture.cpp")
        flags = ["/nologo", "/std:c++20", "/EHsc", "/MT", "/O1", "/utf-8"]
        libs = ["kernel32.lib", "d3d11.lib"]
        if not native:
            sdk = args.sdk.resolve()
            include = sdk / "sdk/include"
            flags += ["--target=x86_64-pc-windows-msvc", "-fuse-ld=lld"]
            for path in [sdk / "crt/include", include / args.sdk_version / "ucrt",
                         include / args.sdk_version / "um", include / args.sdk_version / "shared",
                         include / "cppwinrt"]:
                if not path.is_dir():
                    parser.error(f"missing SDK include directory {path}")
                flags += ["/imsvc", str(path)]
            libs += [f"/libpath:{sdk / directory}" for directory in
                     ["crt/lib/x86_64", "sdk/lib/um/x86_64", "sdk/lib/ucrt/x86_64"]]
        subprocess.run([compiler, *flags, "pixel_fixture.cpp", "/Fepixel_fixture.exe", "/link", *libs],
                       cwd=work, check=True)
        command = [str(work / "pixel_fixture.exe")] if native else [wine, "pixel_fixture.exe"]
        return subprocess.run(command, cwd=work).returncode


if __name__ == "__main__":
    raise SystemExit(main())
