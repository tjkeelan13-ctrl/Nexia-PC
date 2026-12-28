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
#include "../../corpus/downloader/cm_title_files.h"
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
harness += section(loader, "struct GhLaunchMarker {", "static std::wstring GhUtf8ToW(")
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
    if (path==L"gh_graphics_220.txt" || path==L"gh_graphics_70.txt" || path==L"gh_graphics_10.txt" || path==L"gh_graphics_4000.txt") {
        out.assign(graphicsRecord.begin(),graphicsRecord.end()); return out.size()>0 && out.size()<=max;
    }
    assert(path == stamp); out.assign(saved.begin(),saved.end()); return !saved.empty() && out.size() <= max;
}
bool WriteFileAtomic(const std::wstring& path, const std::string& data) {
    assert(path == stamp); if (!writeOK) return false; saved=data; return true;
}
}
static std::wstring LuiInstallDir(unsigned, const std::wstring&) { return L"game"; }
static std::wstring badFile;
static constexpr unsigned completeSize = 256u << 20;
static unsigned badSize = 0;
static bool wrongMachine = false;
static unsigned LuiFileSize(const std::wstring& path) { return path==badFile ? badSize : size; }
static bool LuiAmd64Image(const std::wstring& path) {
    return LuiFileSize(path)>=64 && !(path==badFile && wrongMachine);
}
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
    assert(resolve(L"order.dll") == L"game\\bin\\win64\\order.dll");
    assert(resolve(L"order.dll", L"game\\") == L"game\\bin\\win64\\order.dll");
    assert(resolve(L"hint.dll") == L"game\\bin\\win64\\hint.dll");
    assert(resolve(L"hint.dll", L"game\\hint\\") == L"game\\hint\\hint.dll");
    assert(ghlibpath::Resolve(L"order.dll", L"game\\", {}, {}, hint, exists) == L"game\\order.dll");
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
    // A new campaign after the tram must survive the two restart paths
    // without becoming an option for another title that uses hl.exe.
    selectedApp=70;
    const auto* hl = LuiSteamInstallTitle(70);
    assert(hl && hl->installCwd && hl->afterIntroMap==L"c1a0");
    auto initial=GuestExtraArgs(L"hl.exe");
    assert(initial.find(L"+map")==std::wstring::npos);
    for (const auto& reason : {"", "steam-retry", "steam-retry-vanilla"}) {
        GhLaunchMarker marker;
        std::vector<std::string> fields{"hl","hl.exe","70"};
        if (*reason) fields.push_back(reason);
        fields.push_back("after-intro");
        GhReadLaunchOptions(marker,fields);
        assert(marker.afterIntro && marker.steamRetry==bool(*reason));
        assert(marker.vanilla==(std::string(reason)=="steam-retry-vanilla"));
        g_afterIntroOnce=marker.afterIntro;
        assert(GuestExtraArgs(L"hl.exe")==initial+L" +map c1a0");
    }
    GhLaunchMarker normal;
    GhReadLaunchOptions(normal, {"hl","hl.exe","70","steam-retry"});
    assert(normal.steamRetry && !normal.afterIntro);
    GhReadLaunchOptions(normal, {"hl","hl.exe","70","unknown","after-intro"});
    assert(!normal.afterIntro && !normal.steamRetry);
    selectedApp=10;
    assert(GuestExtraArgs(L"hl.exe").find(L"+map")==std::wstring::npos);
    selectedApp=0;
    assert(GuestExtraArgs(L"hl.exe").find(L"+map")==std::wstring::npos);
    selectedApp=70;
    g_customRun=true; assert(GuestExtraArgs(L"hl.exe")==g_customArgs); g_customRun=false;
    model="ONE"; assert(GuestExtraArgs(L"hl.exe").ends_with(L"-w 1280 -h 720 +map c1a0"));
    model="SERIES_X"; g_afterIntroOnce=false;
    assert(GuestExtraArgs(L"hl.exe")==initial);
    GhTitle profile=*hl; profile.afterIntroMap=L"other"; profile.installCwd=false;
    GhTitleUsePackagedGraphics(hl,profile);
    assert(profile.afterIntroMap==L"c1a0" && profile.installCwd);
    GhTitleUsePackagedGraphics(nullptr,profile); assert(profile.afterIntroMap.empty() && !profile.installCwd);
    for (auto name : {"../map", "a +quit", "a;b", ""}) {
        ghjson::Value parsed; std::string why,notes;
        std::string doc=R"({"schema":"greenhouse.title/1","id":"demo","match":{"exe":"demo.exe","launch":"demo.exe","steamAppId":70,"afterIntroMap":")";
        doc+=name; doc+="\"}}";
        assert(ghjson::Parse(doc,parsed,why));
        GhTitle invalid; assert(!GhTitleFromJson(parsed,invalid,why,notes));
    }
    selectedApp=4000;
    const GhTitle& title = *LuiSteamInstallTitle(4000);
    assert(title.installCwd && title.afterIntroMap.empty());
    assert(title.idlePump && !hl->idlePump && hl->playMenu.empty());
    assert(title.playMenu.size()==8);
    const auto ordinary=GuestExtraArgs(title.launch);
    assert(ordinary.find(L"+map")==std::wstring::npos);
    for (const auto& choice : title.playMenu) {
        for (const auto& reason : {"", "steam-retry", "steam-retry-vanilla"}) {
            std::vector<std::string> fields{title.id,"gmod_win64.exe","4000"};
            if (*reason) fields.push_back(reason);
            fields.push_back("play="+choice.key);
            GhLaunchMarker marker;
            GhReadLaunchOptions(marker,fields);
            assert(marker.choice==choice.key && !marker.afterIntro);
            assert(marker.steamRetry==bool(*reason));
            assert(marker.vanilla==(std::string(reason)=="steam-retry-vanilla"));
            g_playChoiceOnce=marker.choice;
            assert(GhMatchChoice(&title,selectedApp,marker.choice)==&choice);
            assert(!GhMatchChoice(hl,70,marker.choice) && !GhMatchChoice(&title,0,marker.choice));
            auto args=GuestExtraArgs(title.launch);
            assert(args==ordinary+(choice.args.empty()?std::wstring():L" "+choice.args));
            assert(choice.pauseWorkshop==choice.key.starts_with("clean-"));
            assert(choice.pauseWorkshop==(args.find(L"-noaddons -noworkshop")!=std::wstring::npos));
            if (choice.key.ends_with("construct")) assert(args.ends_with(L"+gamemode sandbox +maxplayers 1 +map gm_construct"));
            if (choice.key.ends_with("flatgrass")) assert(args.ends_with(L"+gamemode sandbox +maxplayers 1 +map gm_flatgrass"));
            if (choice.key=="servers") assert(args.ends_with(L"+gamemenucommand OpenServerBrowser"));
            if (choice.key=="options") assert(args.ends_with(L"+gamemenucommand OpenOptionsDialog"));
            if (choice.key=="menu") assert(args==ordinary);
        }
    }
    selectedApp=70; assert(GuestExtraArgs(L"hl.exe")==initial);
    selectedApp=4000; g_playChoiceOnce="construct +quit";
    assert(GuestExtraArgs(title.launch)==ordinary);
    g_playChoiceOnce.clear();
    GhReadLaunchOptions(normal,{"garrysmod","gmod_win64.exe","4000","bad","play=construct"});
    assert(normal.choice.empty());
    GhTitle override=title;
    override.playMenu[0].args=L"+quit";
    GhTitleUsePackagedGraphics(&title,override);
    assert(override.playMenu.front().args==title.playMenu.front().args);
    GhTitleUsePackagedGraphics(nullptr,override);
    assert(override.playMenu.empty() && !override.idlePump);
    assert(GuestExtraArgs(title.launch)==ordinary);
    // Test the image probe without loading any game content.
    uint8_t pe[256]{'M','Z'}; pe[60]=80; pe[80]='P'; pe[81]='E';
    pe[84]=0x64; pe[85]=0x86; pe[104]=0x0b; pe[105]=0x02;
    assert(ghtitlefiles::Amd64(pe,sizeof pe));
    assert(!ghtitlefiles::Amd64(pe,105));
    pe[84]=0x4c; pe[85]=0x01; assert(!ghtitlefiles::Amd64(pe,sizeof pe));
    pe[63]=0xff; assert(!ghtitlefiles::Amd64(pe,sizeof pe));
    for (unsigned denied : {4001U,4002U})
        assert(!ghtitlefiles::Complete(4000,"public",[&](auto file) { return file.depot!=denied; }));
    assert(ghtitlefiles::Complete(70,"public",[](auto) { return false; }));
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
    for (auto branch : {"", "public", "x86-64"}) {
        auto stale=local;
        stale.steamBranch=branch;
        stale.argsByConsole={{"SERIES_X",L"old"}};
        stale.steamSkipDepots={4002};
        GhTitleApplySteamRoute(title,stale);
        GhTitleUsePackagedGraphics(&title,stale);
        assert(stale.steamBranch=="public" && stale.launch==title.launch && stale.input=="custom");
        assert(stale.installCwd && stale.argsByConsole.empty() && stale.steamSkipDepots.empty());
    }
    auto same=title; same.libraryDir=L"bin\\"; same.steamBranch.clear();
    GhTitleApplySteamRoute(title,same); assert(same.libraryDir==title.libraryDir && same.steamBranch=="public");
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
    size = completeSize;
    assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && calledWith==GH_ACQ_VERIFY && saved.empty());
    transferOK=true; ghdl::marker=ghdl::InstallState::Incomplete;
    assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && saved.empty());
    ghdl::marker=ghdl::InstallState::Complete; size=0;
    assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && saved.empty());
    size=completeSize; writeOK=false;
    assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && saved.empty());
    writeOK=true;
    assert(LuiAcquireGame(api,row,GH_ACQ_NEW) && LuiSteamBranchMatches(L"game\\",title));
    assert(LuiAcquireGame(api,row,GH_ACQ_NEW) && calledWith==GH_ACQ_NEW);
    // The previous release's complete marker stays valid on a healthy tree.
    assert(saved=="app=4000\nbranch=public\nlayout=2\n");
    bool angular=false, controller=false, chromium=false;
    for (const auto& file : ghtitlefiles::Files) {
        if (file.app!=4000) continue;
        const std::string_view relative=file.path;
        assert(relative.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ/")==relative.npos);
        assert(file.minBytes>0);
        if (relative=="garrysmod\\html\\js\\thirdparty\\angular.js")
            angular=file.depot==4001 && !file.amd64 && file.minBytes>1;
        if (relative=="garrysmod\\html\\js\\menu\\control.menu.js")
            controller=file.depot==4001 && !file.amd64 && file.minBytes>1;
        if (relative=="bin\\win64\\libcef.dll")
            chromium=file.depot==4002 && file.amd64 && file.minBytes>64;
        badFile=std::wstring(L"game\\")+GhUtf8ToW(file.path);
        badSize=0;
        assert(!LuiSteamBranchMatches(L"game\\",title));
        assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && calledWith==GH_ACQ_VERIFY);
        if (file.minBytes>1) {
            badSize=file.minBytes-1;
            assert(!LuiSteamBranchMatches(L"game\\",title));
            assert(!LuiAcquireGame(api,row,GH_ACQ_NEW) && calledWith==GH_ACQ_VERIFY);
            badSize=file.minBytes;
            assert(LuiSteamBranchMatches(L"game\\",title));
        }
        if (file.amd64) {
            badSize=completeSize;
            wrongMachine=true;
            assert(!LuiSteamBranchMatches(L"game\\",title));
            wrongMachine=false;
        }
        badFile.clear();
        assert(LuiSteamBranchMatches(L"game\\",title));
    }
    assert(angular && controller && chromium);
    saved="app=4000\nbranch=public\n"; // old marker does not validate both depots
    assert(!LuiSteamBranchMatches(L"game\\",title));
    assert(LuiAcquireGame(api,row,GH_ACQ_NEW) && calledWith==GH_ACQ_VERIFY);
    assert(LuiSteamBranchMatches(L"game\\",title));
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
print("Steam routes, menu integrity, Sandbox, Workshop modes and campaign starts passed")
