"""Generate public notes from the integrated changelog since the preceding release."""
from pathlib import Path
import re
import subprocess
import sys

def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()

def changes(revision):
    file = git("show", f"{revision}:CHANGELOG.md")
    section = file.split("## Experimental integration builds", 1)[-1].split("\n## ", 1)[0]
    return [s.strip() for s in section.splitlines() if s.startswith("- ")]

version, commit, repo, run, output = sys.argv[1:]
if not re.fullmatch(r"\d+\.\d+\.\d+\.\d+", version):
    sys.exit("Invalid package version")
prior = subprocess.run(["git", "describe", "--tags", "--match", "v0.1.2.*", "--abbrev=0",
                        commit + "^"], text=True, capture_output=True)
base = prior.stdout.strip() if prior.returncode == 0 else ""
before = set(changes(base)) if base else set()
new = [line for line in changes(commit) if line not in before]
if not new and base:
    new = ["- " + line for line in git("log", "--no-merges", "--format=%s", base + ".." + commit).splitlines()[:14]]
    if not new:
        new = ["- Rebuilt the signed experimental package."]
heading = f"Changes since {base.removeprefix('v')}" if base else "Included changes"
# Relative documentation URLs in CHANGELOG.md resolve on GitHub under the source commit.
notes = re.sub(r"\]\((?!(?:https?://|#))([^\s)]+)\)", lambda m: f"](https://github.com/{repo}/blob/{commit}/{m[1]})", "\n".join(new))
Path(output).write_text(f"## {heading}\n\n{notes}\n\nInstall the signed **Nexia-PC-{version}-x64-test.msix** in Xbox Series X Developer Mode. The public certificate and SHA-256 checksum are included.\n\n[Build and tests](https://github.com/{repo}/actions/runs/{run})\n", encoding="utf-8")
