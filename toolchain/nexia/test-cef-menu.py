#!/usr/bin/env python3
"""Exercise the launcher's CEF import and callback code with synthetic C API tables."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[2]
loader = (root / "src/loader/guest_loader.cpp").read_text()


def section(start, end):
    pos = loader.index(start)
    return loader[pos:loader.index(end, pos)]


code = r"""
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <cassert>
#include <string>
#include <unordered_map>
#define _stricmp strcasecmp
#define _wcsicmp wcscasecmp
static unsigned progress = 0;
static void GhGmodMenuSignal(unsigned bits) { progress |= bits; }
#include "gh_cef_menu.h"
static bool g_customRun = false;
static unsigned g_launcherSelectedApp = 4000;
static std::wstring g_guestExePath = L"demo.exe";
static int cefMajor = 86;
static int version(int index) { return index==4 ? cefMajor : 4240; }
#define _strnicmp strncasecmp
#define HIWORD(p) ((uintptr_t)(p) >> 16)
using FARPROC = void*;
using HMODULE = void*;
using LPCSTR = const char*;
using DWORD = uint32_t;
static int native, mapped, other;
static void* g_guestImageBase = nullptr;
static bool t_cefWin = false;
static void Diag(const std::string&) {}
static std::string Hex(uintptr_t value) { return std::to_string(value); }
static unsigned GhCfgNum(const wchar_t*, const char*, unsigned fallback) { return fallback; }
static auto& ShimTable() { static std::unordered_map<std::string,void*> shims; return shims; }
static void* GhCefWinLookup(const char*) { return nullptr; }
static void Bed_beginthread() {}
static void Bed_beginthreadex() {}
static void* DsoundImport(const char*, const char*) { return nullptr; }
static bool GhSelfMapIs(HMODULE m) { return m == &mapped; }
static HMODULE GhSelfMapByName(const char* name) { assert(!strcmp(name, "libcef.dll")); return &mapped; }
static HMODULE GetModuleHandleW(const wchar_t* name) { assert(!wcscmp(name, L"libcef.dll")); return &native; }
static void PinGuestModule(HMODULE m, const char*) { assert(!GhSelfMapIs(m)); }
static void* MakeCallLogThunk(const char*, const char*, void* f) { return f; }
static void* GhGuestMainExport(HMODULE, const char*) { return nullptr; }
static HMODULE current;
static HMODULE LoadGuestDll(const char*, std::wstring_view) { return current; }
static int originalInit(const void*, const void*, void*, void*) { return 7; }
static int originalExec(const void*, void*, void*) { return 42; }
static void* lookup(const char* name) {
    if (!HIWORD(name)) return &other;
    if (!strcmp(name, "cef_initialize")) return (void*)&originalInit;
    if (!strcmp(name, "cef_version_info")) return (void*)&version;
    if (!strncmp(name,"cef_",4) && strcmp(name,"cef_execute_process") && strcmp(name,"cef_unknown"))
        return &other; // export-presence test only
    if (!strcmp(name, "cef_execute_process")) return (void*)&originalExec;
    return nullptr;
}
static void* GhSelfMapExport(HMODULE m, const char* name) { return GhSelfMapIs(m) ? lookup(name) : nullptr; }
static void* GetProcAddress(HMODULE m, const char* name) { return GhSelfMapIs(m) ? nullptr : lookup(name); }
"""
code += section("static std::string GhDllBaseName(", "static HMODULE GhSelfMapFind(")
code += section("static void* GhCefWrapExport(const char* fn, void* real);", "static bool GhCefWinCaller(")
code += section("static FARPROC GhCefDelayExport(", "static FARPROC WINAPI Bed_GetProcAddress(")
code += "static FARPROC delay(HMODULE mod, LPCSTR name) {\n"
code += section("// #146: a module we mapped ourselves is invisible", "// ----------------")
# Substitute a test entry for the Windows-only guest entry discovery and invocation.
code += section("namespace ghcef {", "// WinMain's")
code += r"""
static void* candidate = nullptr;
static int child(void*) {
    return ((ExecuteProcess)delay(current, "cef_execute_process"))(nullptr,candidate,nullptr);
}
static ChildMain FindChildMain() { return &child; }
static int RunChildMain(ChildMain fn, void* instance, DWORD*) { return fn(instance); }
"""
code += "#define GH_LAUNCHER 1\n"
code += section("static void LendRenderHandler(", "// XInput's DLLs are imported")
code += "#undef GH_LAUNCHER\n"
code += section("static void* ResolveImport(const char* dll,", "// ----------------")
code += r"""
using namespace ghcef;
static int refs = 0, hooks = 0;
static void retain(void*) { ++refs; }
static int release(void*) { --refs; return 0; }
static void* render(void* self) { retain(self); return self; }
static void hook(void*, const void*, void*) { ++hooks; }
struct App {
    size_t size = sizeof(App);
    void (*add)(void*) = retain;
    int (*drop)(void*) = release;
    void* reserved[2]{};
    CmdHook command = hook;
    void* unused[3]{};
    GetHandler renderer = nullptr;
};
static_assert(offsetof(App,command)==40 && offsetof(App,renderer)==72);
int main() {
    for (auto module : {&native, &mapped}) {
        current = module;
        const auto init = (Initialize)ResolveImport("bin/win64/LIBCEF.dll","cef_initialize");
        const auto exec = (ExecuteProcess)ResolveImport("libcef","cef_execute_process");
        assert(init == &Init && exec == &Exec);
        assert(delay(module,"cef_initialize") == (void*)init);
        assert(delay(module,"cef_execute_process") == (void*)exec);
        assert(!delay(module,"cef_unknown"));
        assert(delay(module,(const char*)3)==&other);
        assert(GhCefWrapExport("cef_initialize",(void*)init)==(void*)init);
        assert(GhCefWrapExport("cef_execute_process",(void*)exec)==(void*)exec);
        assert(exec(nullptr,nullptr,nullptr)==42);
        App app, source;
        source.renderer = render;
        candidate = &source;
        const int before = refs;
        assert(init(nullptr,nullptr,&app,nullptr)==7);
        assert(refs == before+1 && app.renderer && app.renderer(&app)==&source);
        release(&source);
        const size_t shortTable = sizeof(size_t);
        const int count = hooks;
        app.command(&app,nullptr,(void*)&shortTable);
        assert(hooks==count+1);
        assert(init(nullptr,&shortTable,&app,nullptr)==7 && refs==before+1);
        App retry;
        candidate = nullptr;
        assert(init(nullptr,nullptr,&retry,nullptr)==7 && !retry.renderer);
        assert(!app.renderer(&retry));
        App shortApp;
        shortApp.size=sizeof(size_t);
        candidate = &shortApp;
        assert(init(nullptr,nullptr,&retry,nullptr)==7 && !retry.renderer);
        assert(init(nullptr,nullptr,&shortApp,nullptr)==7 && shortApp.command==hook);
        retry.renderer = render;
        assert(init(nullptr,nullptr,&retry,nullptr)==7 && retry.renderer==render && refs==before+1);
    }
    current = &mapped;
    candidate = nullptr;
    g_guestExePath = L"game\\GMod_win64.exe";
    App menu;
    progress = 0;
    assert(Init(nullptr,nullptr,&menu,nullptr)==7 && menu.renderer==ghcefmenu::Get);
    assert((progress&0x4009)==0x4009 && menu.renderer(&menu));
    assert(progress&16);
    App own;
    own.renderer = render;
    assert(Init(nullptr,nullptr,&own,nullptr)==7 && own.renderer==render);
    App unsupported;
    cefMajor = 137;
    assert(Init(nullptr,nullptr,&unsupported,nullptr)==7 && !unsupported.renderer && (progress&4096));
    cefMajor = 86;
    g_customRun = true;
    App custom;
    assert(Init(nullptr,nullptr,&custom,nullptr)==7 && !custom.renderer);
    g_customRun = false;
    g_launcherSelectedApp = 5;
    assert(Init(nullptr,nullptr,&custom,nullptr)==7 && !custom.renderer);
    current = &other;
    assert(delay(current,"cef_initialize")==(void*)&originalInit);
    assert(ResolveImport("other.dll","cef_execute_process")==(void*)&originalExec);
}
"""
with TemporaryDirectory() as folder:
    test = Path(folder) / "cef-menu"
    subprocess.run(["g++", "-x", "c++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror",
                    "-I", root / "src/loader", "-o", test, "-"], input=code, text=True, check=True)
    subprocess.run([test], check=True)
    subprocess.run(["g++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror",
                    "-I", root / "src/loader", root / "toolchain/test_gh_cef_menu.cpp",
                    "-o", test], check=True)
    subprocess.run([test], check=True)
print("CEF menu imports, delay loads, render callback handoff, retries and short tables passed")
