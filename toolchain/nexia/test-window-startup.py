#!/usr/bin/env python3
"""Build the x64 main-window and guest menu regression against the launcher's actual USER32 beds."""
import argparse
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
LOADER = ROOT / "src/loader"

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--profile", type=Path, default=ROOT / "corpus/titles/geometrydash.ghtitle.json")
parser.add_argument("--emit", type=Path, help="directory for generated includes when cross compiling")
args = parser.parse_args()

profile = json.loads(args.profile.read_text(encoding="utf-8"))
if (profile["match"]["steamAppId"] != 322170 or
        profile["match"]["exe"].lower() != "geometrydash.exe" or
        profile["knobs"].get("gh_window_creation") != 1 or
        profile["input"] != "builtin-geometrydash" or
        profile["knobs"].get("gh_mesa_gl") != 1):
    raise SystemExit("Geometry Dash is missing its x64 window-creation profile")

loader = (LOADER / "guest_loader.cpp").read_text(encoding="utf-8")
for name in ("RegisterClassW", "CreateWindowExW", "DestroyWindow", "SetWindowLongPtrW",
             "GetWindowLongPtrW", "DefWindowProcW", "PeekMessageW", "DispatchMessageW",
             "GetAsyncKeyState", "GetKeyState", "GetKeyboardState", "GetRawInputData"):
    if not re.search(r'\{"' + name + r'",\s*\(void\*\)&Bed_' + name + r"\}", loader):
        raise SystemExit(f"Missing USER32 route for {name}")

# Only substitute platform facilities outside the synthetic main window. The
# creation, class state, focus queue, dispatch and extra-byte beds compile verbatim.
def section(start, end):
    at = loader.index(start)
    return loader[at:loader.index(end, at)]

sections = (
    ("static unsigned GhCfgNumZ(const wchar_t* file, const char* envName, unsigned dflt)\n{",
     "// Copy a package seed tree"),
    ("struct GhWndClass {", "// Real USB keyboard & mouse"),
    ("static ATOM   WINAPI Bed_RegisterClassExW", "// The requested rect"),
    ('#include "gh_window_properties.h"', "static BOOL   WINAPI Bed_ShowWindow"),
    ("static LRESULT WINAPI Bed_DefWindowProcW", "static BOOL   WINAPI Bed_PeekMessageA"),
    ("static LRESULT WINAPI Bed_DispatchMessageW", "// Unity also pumps via the ANSI"),
    ("static void KM_Push(UINT msg, WPARAM wp, LPARAM lp){", "// §57."),
    ("static void PushRawMouse(USHORT buttonFlags", "// The guest's cursor visibility"),
    ("static void ApplyMouseSample(unsigned buttons", "#ifdef GH_LAUNCHER\nstatic void OverlayPollChord"),
    ("static SHORT WINAPI Bed_GetAsyncKeyState(int vk){", "static BOOL  WINAPI Bed_GetCursorPos"),
    ("static UINT WINAPI Bed_GetRawInputBuffer(void* pData", "// The rest of the raw-input family."),
    ("static UINT GhReadRawInput(HRAWINPUT handle", "// #199 bit 2. Once"),
    ("static LONG_PTR GhFakeWndLong", "static LRESULT  WINAPI Bed_DefWindowProcA"),
)
beds = "\n".join(section(start, end) for start, end in sections)
# The window fixture includes the real input interpreter after the generated
# USER32 beds. Check the shared entry points even on hosts without MSVC.
fixture = (ROOT / "toolchain/test_gh_window_startup.cpp").read_text(encoding="utf-8")
forward = fixture.split('#include "gh_test_window_beds.inc"', 1)[0]
for fn in ("GhInputFilterMerged", "GhGuestMenuCapture", "GhInputGamePointer"):
    if fn + "(" in beds and fn + "();" not in forward:
        raise SystemExit(f"Window fixture needs a forward declaration for {fn}")

# Exercise the actual x86 import callback with a 32-bit stdcall argument array.
x86 = (LOADER / "x86/gh_x86_beds.h").read_text(encoding="utf-8")
route = x86.index('GH_X86_BED(R, "user32.dll", "GetRawInputData", 20,')
start = x86.index("[]", route)
beds += "\nstruct Machine {};\nstatic auto readX86RawInput = " + x86[start:x86.index("});", start) + 1] + ";\n"

def emit(directory):
    (directory / "gh_test_window_beds.inc").write_text(beds, encoding="utf-8")
    xinput = section("static DWORD WINAPI Bed_XInputGetState(DWORD idx", "static DWORD WINAPI Bed_XInputGetCapabilities")
    (directory / "gh_test_window_xinput.inc").write_text(xinput, encoding="utf-8")
    wgi = section("static HRESULT STDMETHODCALLTYPE Hook_WgiPadRead(void* self",
                  "static HRESULT STDMETHODCALLTYPE Hook_WgiNavRead(void* self")
    (directory / "gh_test_window_wgi.inc").write_text(wgi, encoding="utf-8")
    knob = profile["knobs"]["gh_window_creation"]
    (directory / "gh_test_window_profile.inc").write_text(
        f"constexpr unsigned kProfileWindowCreation = {knob};\n", encoding="utf-8")


if args.emit:
    emit(args.emit)
else:
    with TemporaryDirectory() as scratch:
        temp = Path(scratch)
        emit(temp)
        subprocess.run(["cl.exe", "/nologo", "/std:c++20", "/EHsc", "/MT", "/O1", "/utf-8",
                        f"/I{LOADER}", f"/I{temp}", str(ROOT / "toolchain/test_gh_window_startup.cpp"),
                        "/Fe:window.exe", "/link", "user32.lib"], cwd=temp, check=True)
        subprocess.run([str(temp / "window.exe")], cwd=temp, check=True, timeout=30)
