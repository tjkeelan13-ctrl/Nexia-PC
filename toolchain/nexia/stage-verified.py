#!/usr/bin/env python3
"""Build and verify a launcher stage, optionally comparing an independent rebuild."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[2]


def stage(version, output, profile):
    subprocess.run(
        [ROOT / "toolchain/iterate-launcher.sh", version, "0.0.0.0"],
        cwd=ROOT,
        env={**os.environ, "GH_STAGE_ONLY": str(output), "GH_STAGE_PROFILE": profile},
        check=True,
    )


def check_payload(version, output, inventory, mode, profile):
    subprocess.run(
        [sys.executable, ROOT / "toolchain/nexia/check-payload.py",
         output / "stage", version, mode, inventory, "--profile", profile],
        cwd=ROOT,
        check=True,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version", help="four-part Xbox package version")
    parser.add_argument("output", type=Path, help="new output directory")
    parser.add_argument("--repeat", action="store_true", help="require matching payloads")
    parser.add_argument("--profile", choices=("baseline", "steam-library"), default="baseline")
    args = parser.parse_args()
    output = args.output.absolute()
    inventory = output / "PAYLOAD-SHA256SUMS.txt"
    try:
        stage(args.version, output, args.profile)
        check_payload(args.version, output, inventory, "--write-sha256", args.profile)
        if args.repeat:
            with TemporaryDirectory(prefix="nexia-rebuild-") as temporary:
                repeated = Path(temporary) / "repeated"
                stage(args.version, repeated, args.profile)
                check_payload(args.version, repeated, inventory, "--verify-sha256", args.profile)
        versions = [
            subprocess.check_output([tool, "--version"], text=True).strip()
            for tool in ("clang-cl", "lld-link")
        ]
        versions.append(f"Repeat build: {'matched' if args.repeat else 'not requested'}")
        versions.append(f"Payload profile: {args.profile}")
        (output / "BUILD-TOOLS.txt").write_text("\n".join(versions) + "\n", encoding="utf-8")
    except (OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Launcher stage verification failed: {error}\n")


if __name__ == "__main__":
    main()
