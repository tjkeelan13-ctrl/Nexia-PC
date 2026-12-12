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
#include "gh_guest_library.h"
#include "gh_console_tuning_policy.h"
#include <cwctype>
#include <filesystem>
#include <dlfcn.h>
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
static std::string saved,graphicsRecord;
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
    if (path==L"gh_graphics_220.txt") {
        out.assign(graphicsRecord.begin(),graphicsRecord.end()); return out.size()>0 && out.size()<=max;
    }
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
harness += r"""
#define GH_LAUNCHER
static unsigned selectedApp=220, g_winW=1920,g_winH=1080;
static const wchar_t* kLocalState=L"";
static const char* model="SERIES_X";
static const char* GhConsoleModelName() { return model; }
static bool g_customRun=false;
static std::wstring g_customArgs,g_guestCmdLineW,g_modArgs;
static unsigned GhTitleAppFor(const std::wstring&) { return selectedApp; }
static const GhTitle* GhTitleByExe(const std::wstring& base,unsigned app) { return GhTitleMatch(base,app); }
static unsigned GhCfgNumZ(const wchar_t*, const char*, unsigned fallback) { return fallback; }
static void Diag(const std::string&) {}
"""
harness += section(loader, "static std::wstring GhGraphicsPath(", "#endif\nstatic std::wstring GuestExtraArgs(")
harness += section(loader, "static std::wstring GuestExtraArgs(", "static std::wstring ReadCfgW(")
harness += section(launcher, "static const GhTitle* LuiSteamInstallTitle(", "static void LuiSrcInstalledScan(")
harness += section(launcher, "static bool LuiAcquireGame(", "template <int K> static bool LuiAddonAcquire(")
harness += r"""
// Exercise host dynamic loading from a source-built public-layout fixture.
static void CheckLibraries(const GhTitle& title) {
    auto nativePath=[](std::wstring name) {
        std::replace(name.begin(),name.end(),L'\\',L'/');
        return std::filesystem::path(name);
    };
    auto exists=[&](const std::wstring& name) { return std::filesystem::is_regular_file(nativePath(name)); };
    auto hint=[] { return std::wstring(L"game\\hint\\"); };
    auto resolve=[&](const wchar_t* name, std::wstring_view importer={}) {
        return ghlibpath::Resolve(name,L"game\\",importer,title.libraryDir,hint,exists);
    };
    auto call=[&](const std::wstring& name) {
        void* handle=dlopen(nativePath(name).c_str(), RTLD_NOW | RTLD_LOCAL);
        assert(handle);
        auto get=(int(*)())dlsym(handle,"fixture_value");
        assert(get);
        int value=get(); dlclose(handle); return value;
    };
    assert(call(resolve(L"engine.dll")) == 1);  // exe in root; bare engine in bin/win64
    assert(call(resolve(L"engine")) == 1);
    assert(call(resolve(L"menu.dll",L"game\\garrysmod\\bin\\win64\\")) == 2);
    assert(resolve(L"menu.dll") == L"game\\menu.dll"); // no previous importer's directory leaks
    assert(resolve(L"order.dll") == L"game\\order.dll");
    assert(resolve(L"hint.dll") == L"game\\hint\\hint.dll");
    assert(resolve(L"bin\\engine.dll",L"game\\bin\\win64\\") == L"game\\bin\\engine.dll");
    assert(resolve(L"X:\\elsewhere\\engine.dll") == L"X:\\elsewhere\\engine.dll");
    assert(ghlibpath::Resolve(L"engine.dll", L"game\\", {}, {}, hint, exists) == L"game\\engine.dll");
}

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
        assert(compatible == (t.steamAppId==70 || t.steamAppId==220 || t.steamAppId==400));
        version=UINT64_MAX;
    }
    // The shared executable must resolve correctly even when CS is enumerated first.
    assert(titles.front().steamAppId == 10);
    assert(GhTitleMatch(L"hl.exe",10)->args.find(L"-game cstrike") != std::wstring::npos);
    assert(GhTitleMatch(L"hl.exe",70)->id == "hl");
    assert(GhTitleMatch(L"hl.exe",0)->id == "hl");
    assert(!GhTitleMatch(L"hl.exe",999));
    // Two engine families share executables. The packaged recommendation
    // follows the matched Steam game, including the menus its engine expects.
    assert(GhTitleMatch(L"hl.exe", 70)->input == "builtin-goldsrc");
    assert(GhTitleMatch(L"hl2.exe", 220)->input == "builtin-wasd-vgui");
    assert(GhTitleMatch(L"hl2.exe", 400)->input == "builtin-wasd-vgui");
    // Run the same argument builder used by the x86 and x64 guests.
    const auto stock=GuestExtraArgs(L"hl2.exe");
    assert(stock==L" -game hl2 -condebug -novid");
    graphicsRecord="performance"; assert(GuestExtraArgs(L"hl2.exe")==stock+L" -w 1280 -h 720");
    graphicsRecord="balanced"; assert(GuestExtraArgs(L"hl2.exe")==stock+L" -w 1600 -h 900");
    graphicsRecord="quality"; assert(GuestExtraArgs(L"hl2.exe")==stock+L" -w 1920 -h 1080");
    graphicsRecord="auto"; g_winW=1600; g_winH=900;
    assert(GuestExtraArgs(L"hl2.exe")==stock+L" -w 1600 -h 900");
    model="UNKNOWN"; assert(GuestExtraArgs(L"hl2.exe")==stock); model="SERIES_X";
    g_guestCmdLineW=L"hl2.exe -width 640"; assert(GuestExtraArgs(L"hl2.exe")==stock); g_guestCmdLineW.clear();
    g_modArgs=L" -h 600"; assert(GuestExtraArgs(L"hl2.exe")==stock); g_modArgs.clear();
    g_customRun=true; g_customArgs=L" -w 800"; assert(GuestExtraArgs(L"hl2.exe")==g_customArgs); g_customRun=false;
    graphicsRecord="bad"; assert(GuestExtraArgs(L"hl2.exe")==stock);
    const GhTitle& title = *LuiSteamInstallTitle(4000);
    assert(title.steamBranch == "public" && title.launch == L"gmod_win64.exe");
    assert(title.libraryDir == L"bin\\win64\\");
    CheckLibraries(title);
    for (auto field : {R"("")", R"("../bin")", R"("X:/bin")", R"("/bin")", R"("bin//win64")", R"(4)"}) {
        ghjson::Value parsed; std::string why, notes;
        std::string data = R"({"schema":"greenhouse.title/1","id":"demo","match":{"exe":"demo.exe","libraryDir":)";
        data += field; data += "}}";
        assert(ghjson::Parse(data,parsed,why));
        GhTitle invalid; assert(!GhTitleFromJson(parsed,invalid,why,notes));
    }
    assert(title.workshop && GhTitleMatch(title.exe,4000) == &title);
    assert(title.graphicsEngine == "source" && title.automaticDisplayModels == std::vector<std::string>{"SERIES_X"});
    assert(GhTitleMatch(L"hl.exe",70)->graphicsEngine == "goldsrc");
    assert(GhTitleMatch(L"hl2.exe",400)->automaticDisplayModels.empty());
    GhTitle graphics=title;
    graphics.graphicsEngine="goldsrc"; graphics.automaticDisplayModels={"ONE"};
    GhTitleUsePackagedGraphics(&title,graphics);
    assert(graphics.graphicsEngine==title.graphicsEngine && graphics.automaticDisplayModels==title.automaticDisplayModels);
    graphics.args+=L" -w 1024";
    GhTitleUsePackagedGraphics(&title,graphics); assert(graphics.graphicsEngine.empty() && graphics.automaticDisplayModels.empty());
    graphics=title; GhTitleUsePackagedGraphics(nullptr,graphics); assert(graphics.graphicsEngine.empty());
    GhTitle local = title;
    local.libraryDir.clear(); local.steamBranch = "x86-64"; local.previousSteamBranch.clear();
    local.launch = L"bin\\win64\\gmod.exe"; local.exe = L"gmod.exe"; local.input = "custom";
    auto other = local; other.steamBranch = "another-branch";
    GhTitleApplySteamRoute(title,other); assert(other.exe == L"gmod.exe");
    GhTitleApplySteamRoute(title,local);
    assert(local.launch == title.launch && local.steamBranch == "public" && local.input == "custom");
    assert(local.previousSteamBranch == "x86-64" && local.libraryDir == title.libraryDir);
    local.libraryDir.clear(); GhTitleApplySteamRoute(title,local); assert(local.libraryDir == title.libraryDir);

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
    subprocess.run(["g++", "-std=c++20", "-O1", "-I", ROOT / "src/loader", source, "-ldl", "-o", test], check=True)
    for subdir, module, value in [("bin/win64", "engine", 1), ("garrysmod/bin/win64", "menu", 2)]:
        folder = work / "game" / subdir
        folder.mkdir(parents=True)
        subprocess.run(["cc", "-x", "c", "-shared", "-fPIC", "-o", folder / (module + ".dll"), "-"],
                       input=f"int fixture_value(void) {{ return {value}; }}", text=True, check=True)
    for relative in ["order.dll", "bin/win64/order.dll", "hint/hint.dll", "bin/win64/hint.dll"]:
        candidate = work / "game" / relative
        candidate.parent.mkdir(exist_ok=True)
        candidate.touch()
    subprocess.run([test, *(ROOT / "corpus/titles" / (name + ".ghtitle.json")
                            for name in ("cstrike", "hl", "garrysmod", "hl2", "portal"))], cwd=work, check=True)
print("Steam title lookup, native library directories, superseded launch routes and interrupted branch updates passed")
