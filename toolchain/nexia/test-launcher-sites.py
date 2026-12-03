"""A public site ID must never misattribute a folded symbol or disclose local data."""
from pathlib import Path
import runpy
from tempfile import TemporaryDirectory

generate = runpy.run_path(str(Path(__file__).with_name("launcher-sites.py")))["generate"]
base = 0x140000000


def row(i, symbol, module="guest_loader.obj"):
    return f" 0001:{i:08x} {symbol} {base + i:016x} f {module}"


with TemporaryDirectory() as tmp:
    src, out = Path(tmp) / "input.map", Path(tmp) / "output.txt"
    rows = [row(i, f"?GhCase{i}@@YAXXZ") for i in range(1, 14)]
    rows.extend([row(14, "?GhFolded@@YAXXZ"), row(14, "external", "vendor.obj"),
                 row(15, "?Private@@YAXXZ", "other.obj"),
                 row(16, "?GhOverload@@YAXH@Z"), row(16, "?GhOverload@@YAXXZ"),
                 row(17, "?GhCaseOverload@@YAXH@Z"), row(18, "?GhCaseOverload@@YAXXZ")])
    src.write_text(f" Preferred load address is {base:016x}\n" + "\n".join(rows))
    generate(src, out)
    result = out.read_text().splitlines()
    assert result[0] == "NexiaLauncherSites/1" and len(result) == 16
    assert all(line.split()[2].startswith("GhCase") for line in result[1:])
    assert len({line.split()[1] for line in result[1:]}) == 15
