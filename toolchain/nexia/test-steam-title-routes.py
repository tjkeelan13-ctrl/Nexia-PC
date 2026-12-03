#!/usr/bin/env python3
"""Exercise the actual launcher title resolver and branch switch with a synthetic provider."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
loader = (ROOT / "src/loader/guest_loader.cpp").read_text()
launcher = (ROOT / "src/loader/launcher_ui.h").read_text()


def section(source, start, end):
    at = source.index(start)
    return source[at:source.index(end, at)]


harness = r"""
#include "gh_json.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#define _wcsicmp wcscasecmp
static std::wstring GhUtf8ToW(const std::string& text) { return {text.begin(),text.end()}; }
static uint64_t version = UINT64_MAX;
static uint64_t GhOwnPackageVersion() { return version; }
"""
harness += section(loader, "struct GhTitleKnob {", "static const GhTitle* g_title")
harness += section(loader, "static bool GhParseVersion(", "// Our own package version")
harness += section(loader, "static bool GhSafeName(", "static void GhTitlesLoadDir(")
harness += "static std::vector<GhTitle> titles; static const auto& GhTitles() { return titles; }\n"
harness += section(loader, "static const GhTitle* GhTitleMatch(", "// The Steam app id a guest path")
harness += r"""
enum { GH_ROW_ACQUIRE, GH_ROW_LAUNCH, GH_ACQ_NEW, GH_ACQ_VERIFY };
struct GhAddonRow { unsigned app; int kind; };
struct GhAddonApi { const char* id; bool (*acquire)(GhAddonRow*,int); };
static constexpr wchar_t stamp[] = L"game\\nexia_steam_branch.txt";
static std::string saved;
static unsigned size = 0;
static bool transferOK = false, writeOK = true;
static int calledWith = -1;
namespace ghdl {
enum class InstallState { Missing, Incomplete, Complete };
static InstallState marker = InstallState::Missing;
static InstallState read_install_marker(const std::wstring&, unsigned) { return marker; }
}
namespace ghrepo {
bool ReadFileAll(const std::wstring& path, std::vector<uint8_t>& out, size_t max) {
    assert(path == stamp); out.assign(saved.begin(),saved.end()); return !saved.empty() && out.size() <= max;
}
bool WriteFileAtomic(const std::wstring& path, const std::string& data) {
    assert(path == stamp); if (!writeOK) return false; saved=data; return true;
}
}
static std::wstring LuiInstallDir(unsigned, const std::wstring&) { return L"game"; }
static unsigned LuiFileSize(const std::wstring& path) { assert(path == L"game\\gmod_win64.exe"); return size; }
static void Diag(const char*) {}
"""
harness += section(launcher, "static const GhTitle* LuiSteamInstallTitle(", "static void LuiSrcInstalledScan(")
harness += section(launcher, "static bool LuiAcquireGame(", "template <int K> static bool LuiAddonAcquire(")
harness += r"""
int main(int argc, char** argv) {
    for (int i=1; i<argc; ++i) {
        std::ifstream input(argv[i]);
        std::string data{std::istreambuf_iterator<char>(input),{}}, why, notes;
        ghjson::Value parsed;
        assert(ghjson::Parse(data.data(),data.size(),parsed,why));
        GhTitle t;
        assert(GhTitleFromJson(parsed,t,why,notes));
        titles.push_back(t);
        version = uint64_t(1) << 32; // builder's older 0.1.0.0 baseline
        GhTitle previous;
        const bool compatible = GhTitleFromJson(parsed,previous,why,notes);
        assert(compatible == (t.steamAppId==70));
        version=UINT64_MAX;
    }
    // The shared executable must resolve correctly even when CS is enumerated first.
    assert(titles.front().steamAppId == 10);
    assert(GhTitleMatch(L"hl.exe",10)->args.find(L"-game cstrike") != std::wstring::npos);
    assert(GhTitleMatch(L"hl.exe",70)->id == "hl");
    assert(GhTitleMatch(L"hl.exe",0)->id == "hl");
    assert(!GhTitleMatch(L"hl.exe",999));
    const GhTitle& title = *LuiSteamInstallTitle(4000);
    assert(title.steamBranch == "public" && title.launch == L"gmod_win64.exe");
    assert(title.workshop && GhTitleMatch(title.exe,4000) == &title);
    GhTitle local = title;
    local.steamBranch = "x86-64"; local.previousSteamBranch.clear();
    local.launch = L"bin\\win64\\gmod.exe"; local.exe = L"gmod.exe"; local.input = "custom";
    auto other = local; other.steamBranch = "another-branch";
    GhTitleApplySteamRoute(title,other); assert(other.exe == L"gmod.exe");
    GhTitleApplySteamRoute(title,local);
    assert(local.launch == title.launch && local.steamBranch == "public" && local.input == "custom");
    assert(local.previousSteamBranch == "x86-64");

    GhAddonApi api{"steam", [](GhAddonRow*,int mode) { calledWith=mode; return transferOK; }};
    GhAddonRow row{4000,GH_ROW_LAUNCH};
    ghdl::marker = ghdl::InstallState::Complete;
    // An existing legacy marker/executable cannot stamp a failed or interrupted update.
    size = 256;
    assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && calledWith==GH_ACQ_VERIFY && saved.empty());
    transferOK=true; ghdl::marker=ghdl::InstallState::Incomplete;
    assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && saved.empty());
    ghdl::marker=ghdl::InstallState::Complete; size=0;
    assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && saved.empty());
    size=256; writeOK=false;
    assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && saved.empty());
    writeOK=true;
    assert(LuiAcquireGame(api,row,GH_ACQ_NEW) && LuiSteamBranchMatches(L"game\\",title));
    saved="app=70\nbranch=public\n"; assert(!LuiSteamBranchMatches(L"game\\",title));
    row.app=70; assert(LuiAcquireGame(api,row,GH_ACQ_NEW) && calledWith==GH_ACQ_NEW);
}
"""
with TemporaryDirectory() as directory:
    work = Path(directory)
    source = work / "routes.cpp"
    source.write_text(harness)
    test = work / "routes"
    subprocess.run(["g++", "-std=c++20", "-O1", "-I", ROOT / "src/loader", source, "-o", test], check=True)
    subprocess.run([test, *(ROOT / "corpus/titles" / (name + ".ghtitle.json")
                            for name in ("cstrike", "hl", "garrysmod"))], check=True)
print("Steam title lookup, superseded launch routes and interrupted branch updates passed")
