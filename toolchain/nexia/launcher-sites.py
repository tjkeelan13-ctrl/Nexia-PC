"""Index unambiguous first-party functions in the package's own x64 linker map."""
from collections import defaultdict
from pathlib import Path
import re
import sys

BASE = re.compile(r"Preferred load address is ([0-9a-fA-F]+)")
CODE = re.compile(r"^\s*0001:[0-9a-fA-F]+\s+(\S+)\s+([0-9a-fA-F]{16})\s+(?:f\s+)?(\S+)\s*$")
LOCAL = re.compile(r"guest_loader(?:-[0-9a-fA-F]+)?\.obj")
FUNCTION = re.compile(r"\?([A-Za-z_][A-Za-z_0-9]{1,95})@@Y\S+")


def generate(map_file, destination):
    base = None
    symbols = defaultdict(set)
    for line in Path(map_file).read_text(encoding="utf-8", errors="replace").splitlines():
        if match := BASE.search(line):
            base = int(match[1], 16)
        if match := CODE.match(line):
            # Keep all aliases, including libraries, to reject folded code that
            # could belong to more than one function.
            symbols[int(match[2], 16)].add((match[1], match[3]))

    if not base:
        raise ValueError("Missing preferred image base")

    unique = {}
    for address, aliases in symbols.items():
        if len(aliases) == 1:
            (symbol, module), = aliases
            match = FUNCTION.fullmatch(symbol)
            if match and LOCAL.fullmatch(module):
                unique[address] = match[1]
    if not 10 < len(unique) <= 65535:
        raise ValueError("Invalid first-party symbol count")
    # Overloads at distinct function starts share a readable name. Assign one
    # package-local ID per start so a receipt resolves to a single map row.
    ordered = sorted(unique, key=lambda address: (unique[address], address))
    ids = {address: index for index, address in enumerate(ordered, 1)}
    lines = ["NexiaLauncherSites/1"]
    for address, name in sorted(unique.items()):
        rva = address - base
        if not 0 < rva <= 0xffffffff:
            raise ValueError("Function outside x64 image")
        lines.append(f"{rva:08x} {ids[address]} {name}")
    Path(destination).write_bytes(("\n".join(lines) + "\n").encode("ascii"))


if __name__ == "__main__":
    generate(*sys.argv[1:])
