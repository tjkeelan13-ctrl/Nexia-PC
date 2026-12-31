// Build with the x64 MSVC developer prompt from the repo root.
// cl /nologo /std:c++20 /EHsc /MT /O1 /I src/loader tests/x86/test_native_dispatch.cpp
#define NOMINMAX
#include <windows.h>
#include "x86/jit/gh_jit_stubs.h"
#include "x86/gh_x86_win.h"
#include "x86/gh_x86_file_commit.h"
#include "x86/gh_x86_process_exit.h"
#include <cassert>
#include <thread>
#include <mutex>
#include <cstdio>
#include "x86/gh_x86_keyboard.h"
#include <filesystem>
#include <fstream>
#include <set>
#include "gh_ovl.h"

// Walk the actual linker outputs with the same PE/export lookup used by a guest.
static std::vector<uint8_t> MapCrtDll(ghx86::Machine::GuestDll& dll, const std::filesystem::path& path)
{
    std::vector<uint8_t> file;
    std::string error;
    assert(ghx86::Machine::read_file(path.wstring(), file));
    assert(ghx86::pe32_parse(file.data(), file.size(), dll.info, error));
    dll.name = path.filename().string();
    dll.base = dll.info.image_base;
    std::vector<uint8_t> image(dll.info.image_size);
    assert(ghx86::pe32_map_into(file.data(), file.size(), dll.info, image.data(), error));
    assert(ghx86::pe32_exports(image.data(), dll.info, dll.exports, error));
    return image;
}

static bool CheckPackagedCrt(const std::filesystem::path& directory, const std::filesystem::path& contract)
{
    ghx86::Machine machine;
    auto& runtime = machine.dlls.emplace_back();
    auto image = MapCrtDll(runtime, directory / "ucrtbase.dll");
    std::ifstream source(contract);
    assert(source.is_open());
    ghx86::Machine::GuestDll* api = nullptr;
    size_t resolved = 0, missing = 0;
    for (std::string line; std::getline(source, line);) {
        line = line.substr(0, line.find('#'));
        const auto begin = line.find_first_not_of(" \r\t");
        if (begin == line.npos) continue;
        line = line.substr(begin, line.find_last_not_of(" \r\t") - begin + 1);
        if (line.front() == '[') {
            assert(line.back() == ']');
            api = &machine.dlls.emplace_back();
            auto bytes = MapCrtDll(*api, directory / line.substr(1, line.size() - 2));
            std::vector<ghx86::Pe32Import> imports;
            std::string error;
            assert(ghx86::pe32_imports(bytes.data(), api->info, imports, error));
            // Forwarders have to bring in the shared CRT before any export is called.
            assert(std::any_of(imports.begin(), imports.end(), [](const auto& imp) {
                return imp.dll == "ucrtbase.dll" && imp.name == "_gh_ucrt_anchor";
            }));
            continue;
        }
        assert(api);
        const auto name = line.substr(0, line.find('='));
        const uint32_t expected = machine.export_addr(runtime, name, 0);
        if (expected && machine.export_addr(*api, name, 0) == expected) ++resolved;
        else {
            if (!missing) std::fprintf(stderr, "First unresolved packaged export: %s!%s\n", api->name.c_str(), name.c_str());
            ++missing;
        }
    }
    std::printf("Packaged x86 CRT exports: %zu resolved, %zu missing\n", resolved, missing);
    if (!resolved || missing) return false;

    // Execute the packaged strlen reached through vcruntime140, with a 32-bit
    // pointer and stack in the interpreter. The input and code are source-built.
    auto* vcruntime = machine.dll_by_name("vcruntime140.dll");
    assert(vcruntime);
    const uint32_t stringOffset = runtime.info.image_size, size = stringOffset + 32768;
    image.resize(size);
    std::memcpy(image.data() + stringOffset, "GoldSrc", 8);
    auto& cpu = machine.cpu;
    cpu.mem_base = reinterpret_cast<uintptr_t>(image.data()) - runtime.base;
    cpu.mem_low = runtime.base;
    cpu.mem_limit = runtime.base + size;
    const uint32_t arg = runtime.base + stringOffset, stackTop = runtime.base + size - 16;
    std::memcpy(image.data() + size - 16, &arg, sizeof arg);
    assert(cpu.call_guest(machine.export_addr(*vcruntime, "strlen", 0), stackTop));
    assert(cpu.run(10000) == ghx86::Status::Halt && cpu.gpr[ghx86::REG_EAX] == 7);

    // Run the shipped wide formatter with guest ABI arguments, including the
    // va_list of 32-bit pointers. Binding and action labels can be localized
    // wide strings or long narrow strings from a configuration file.
    auto* stdio = machine.dll_by_name("api-ms-win-crt-stdio-l1-1-0.dll");
    assert(stdio);
    const auto formatter = machine.export_addr(*stdio, "__stdio_common_vswprintf", 0);
    assert(formatter);
    const auto base = runtime.base + stringOffset;
    auto put = [&](uint32_t address, const void* data, size_t bytes) {
        assert(address >= base && address - base + bytes <= size - stringOffset);
        std::memcpy(image.data() + address - runtime.base, data, bytes);
    };
    const uint32_t format = base, narrow = base + 128, wide = base + 1024;
    const uint32_t values = base + 1200, destination = base + 1536;
    const uint32_t frame = runtime.base + size - 64;
    const std::string label(600, 'K');
    put(narrow, label.c_str(), label.size() + 1);
    const wchar_t key[] = L"\u2190";
    put(wide, key, sizeof key);
    auto formatted = [&](uint32_t flags, uint32_t capacity, const wchar_t* fmt,
                         std::initializer_list<uint32_t> items, bool countOnly = false) {
        put(format, fmt, (wcslen(fmt) + 1) * sizeof(wchar_t));
        put(values, items.begin(), items.size() * sizeof(uint32_t));
        const uint32_t arguments[] = { flags, 0, countOnly ? 0u : destination, capacity, format, 0, values };
        put(frame, arguments, sizeof arguments);
        assert(cpu.call_guest(formatter, frame));
        assert(cpu.run(2000000) == ghx86::Status::Halt);
        return static_cast<int32_t>(cpu.gpr[ghx86::REG_EAX]);
    };
    auto* output = reinterpret_cast<wchar_t*>(image.data() + destination - runtime.base);
    assert(formatted(0, 64, L"%.3s: %ls", {narrow, wide}) == 6 && !wcscmp(output, L"KKK: \u2190"));
    assert(formatted(4, UINT32_MAX, L"%s: %.3S", {wide, narrow}) == 6 && !wcscmp(output, L"\u2190: KKK"));
    assert(formatted(2, 0, L"%hs", {narrow}, true) == 600);
    output[8] = L'!';
    assert(formatted(2, 8, L"%hs", {narrow}) == 600 && !wcscmp(output, L"KKKKKKK") && output[8] == L'!');
    assert(formatted(1, 8, L"%hs", {narrow}) == -1 && output[7] == L'K' && output[8] == L'!');
    assert(formatted(0, 8, L"%hs", {narrow}) < 0 && output[7] == 0 && output[8] == L'!');
    assert(formatted(0, 601, L"%hs", {narrow}) == 600 && output[599] == L'K' && output[600] == 0);
    assert(formatted(0, 64, L"%I64u %ls", {42, 0, wide}) == 4 && !wcscmp(output, L"42 \u2190"));
    std::puts("Packaged x86 CRT binding-label formatting passed.");

    // The narrow formatter is a different export. A binding menu can size
    // an action label first, then render a clipped copy with the same format.
    const auto narrowFormatter = machine.export_addr(*stdio,"__stdio_common_vsprintf",0);
    assert(narrowFormatter);
    auto text = [&](uint32_t flags, uint32_t capacity, const char* fmt,
                    std::initializer_list<uint32_t> items, bool measure = false) {
        put(format,fmt,strlen(fmt)+1);
        put(values,items.begin(),items.size()*sizeof(uint32_t));
        const uint32_t args[] = { flags,0,measure ? 0u : destination,capacity,format,0,values };
        put(frame,args,sizeof args);
        assert(cpu.call_guest(narrowFormatter,frame));
        assert(cpu.run(2000000) == ghx86::Status::Halt);
        return int(cpu.gpr[ghx86::REG_EAX]);
    };
    auto* rendered = reinterpret_cast<char*>(output);
    rendered[8] = '!';
    assert(text(2,8,"%s",{narrow}) == 600 && !strcmp(rendered,"KKKKKKK") && rendered[8]=='!');
    assert(text(4,8,"%s",{narrow}) == -2 && rendered[7]==0 && rendered[8]=='!');
    assert(text(1,8,"%.8s",{narrow}) == 8 && rendered[7]=='K' && rendered[8]=='!');
    assert(text(1,8,"%s",{narrow}) == -1 && rendered[7]=='K' && rendered[8]=='!');
    assert(text(2,0,"%s",{narrow},true) == 600);
    assert(text(2,0,"%s",{narrow}) == 600 && rendered[0]=='K');
    const uint32_t longKey = base+4096;
    const std::wstring binding(600,L'B');
    put(longKey,binding.c_str(),(binding.size()+1)*sizeof(wchar_t));
    assert(text(2,0,"%ls - %.3s",{longKey,narrow},true)==606);
    assert(text(2,607,"%ws - %.3s",{longKey,narrow})==606);
    assert(rendered[599]=='B' && !strcmp(rendered+600," - KKK"));
    // A precision-limited view is not necessarily null-terminated.
    const uint32_t end = runtime.base + size;
    put(end-4,"Jump",4);
    assert(text(2,5,"%.4s",{end-4})==4 && !strcmp(rendered,"Jump"));
    put(end-4,L"RT",4);
    assert(text(2,3,"%.2ls",{end-4})==2 && !strcmp(rendered,"RT"));
    std::puts("Packaged x86 CRT narrow key names, truncation and length queries passed.");

    // Check the shipped x86 implementation in the guest interpreter. A
    // successful return alone did not detect the old constant-result stub.
    auto* crtRuntime = machine.dll_by_name("api-ms-win-crt-runtime-l1-1-0.dll");
    assert(crtRuntime);
    const auto control = machine.export_addr(*crtRuntime, "_controlfp_s", 0);
    assert(control);
    auto fp = [&](unsigned value, unsigned mask) {
        const uint32_t args[] = { destination, value, mask };
        put(frame,args,sizeof args);
        assert(cpu.call_guest(control,frame));
        assert(cpu.run(50000)==ghx86::Status::Halt && cpu.gpr[ghx86::REG_EAX]==0);
        uint32_t result;
        std::memcpy(&result,output,4);
        return result;
    };
    const auto savedCw=cpu.fpu_cw;
    const auto savedMx=cpu.mxcsr;
    cpu.fpu_cw=0x27f;
    cpu.mxcsr=0x1f80;
    assert(fp(0,0)==0x9001f);
    assert(fp(0x20300,0x30300)==0xa031f);
    assert(cpu.fpu_cw==0xc7f && cpu.mxcsr==0x7f80);
    assert(fp(0,0x80000)==0xa031f); // denormal mask stays untouched
    assert(fp(0x10000,0x30300)==0x9001f);
    assert(cpu.fpu_cw==0x27f && cpu.mxcsr==0x1f80);
    cpu.mxcsr |= 0x2000;
    assert(fp(0,0)&0x80000000u);
    cpu.fpu_cw=savedCw;
    cpu.mxcsr=savedMx;
    std::puts("Packaged x86 CRT precision, rounding and control queries passed.");

    // Execute both actual CRT exits through emulated kernel32 call gates. An
    // ordinary exit(3) must never be reported as abort. No guest text is read.
    std::vector<ghx86::Pe32Import> imports;
    std::string error;
    assert(ghx86::pe32_imports(image.data(), runtime.info, imports, error));
    cpu.thunk_base = runtime.base + size;
    cpu.thunk_end = cpu.thunk_base + 16;
    const uint32_t debugGate = cpu.thunk_base, exitGate = cpu.thunk_base + 8;
    for (const auto& imp : imports) {
        if (imp.dll == "kernel32.dll" && imp.name == "OutputDebugStringA")
            std::memcpy(image.data() + imp.iat_rva, &debugGate, 4);
        if (imp.dll == "kernel32.dll" && imp.name == "ExitProcess")
            std::memcpy(image.data() + imp.iat_rva, &exitGate, 4);
    }
    runtime.path = (directory / "ucrtbase.dll").wstring();
    runtime.size = runtime.info.image_size;
    const auto savedDirectory = ghx86::g_x86_sys_dir;
    ghx86::g_x86_sys_dir = ghx86::Machine::dir_of(runtime.path);
    const uint32_t code = 3;
    put(frame, &code, 4);
    assert(cpu.call_guest(machine.export_addr(runtime, "_exit", 0), frame));
    assert(cpu.run(10000) == ghx86::Status::HostCall && cpu.host_call_target == exitGate);
    using E = ghcollect::TraceEvent;
    assert(machine.crt_abort_observed.load() == E::None);
    auto& fixtureModule = machine.dlls.emplace_back();
    fixtureModule.base = base;
    fixtureModule.size = 4096;
    auto checkAbort = [&](const char* function, E expected, const char* owner = "") {
        fixtureModule.name = owner;
        machine.crt_abort_observed.store(E::None);
        const auto target = machine.export_addr(runtime,function,0);
        // Deliberately invalid sentinels. Fatal paths must not dereference
        // arbitrary assertion text or attempt to format an exception string.
        const uint32_t args[] = {1,2,3};
        put(frame,args,sizeof args);
        assert(target && cpu.call_guest(target,frame));
        if (*owner) put(frame-4,&narrow,4); // synthetic return into the named fixture module
        assert(cpu.run(10000) == ghx86::Status::HostCall && cpu.host_call_target == debugGate);
        bool ok = true;
        auto ret = cpu.pop32(ok);
        const auto marker = cpu.pop32(ok);
        assert(ok);
        machine.observe_crt_debug_pointer(narrow); // a label in user-owned data
        machine.observe_crt_debug_pointer(marker+1);
        ghx86::g_x86_sys_dir = L"DifferentFolder\\";
        machine.observe_crt_debug_pointer(marker);
        assert(machine.crt_abort_observed.load() == E::None);
        ghx86::g_x86_sys_dir = ghx86::Machine::dir_of(runtime.path);
        machine.observe_crt_debug_pointer(marker);
        assert(machine.crt_abort_observed.load() == expected);
        cpu.eip = ret;
        assert(cpu.run(10000) == ghx86::Status::HostCall && cpu.host_call_target == exitGate);
        cpu.pop32(ok);
        assert(cpu.pop32(ok) == 3 && ok);
    };
    checkAbort("abort",E::X86CrtAbort);
    checkAbort("_assert",E::X86CrtAssert);
    checkAbort("_wassert",E::X86CrtAssert);
    checkAbort("_assert",E::X86AssertGameUi,"gameui.dll");
    checkAbort("_wassert",E::X86AssertVgui,"vgui2.dll");
    checkAbort("_wassert",E::X86AssertInput,"sdl2.dll");
    checkAbort("_assert",E::X86AssertEngine,"sw.dll");
    checkAbort("_assert",E::X86AssertFiles,"filesystem_stdio.dll");
    checkAbort("_wassert",E::X86CrtAssert,"unlisted.dll");
    checkAbort("terminate",E::X86CrtTerminate);
    checkAbort("__std_terminate",E::X86CrtTerminate);
    checkAbort("_purecall",E::X86CrtPurecall);
    checkAbort("_invalid_parameter_noinfo_noreturn",E::X86CrtParameter);
    checkAbort("?_Xlength_error@std@@YAXPBD@Z",E::X86CrtLength);
    checkAbort("?_Throw_C_error@std@@YAXH@Z",E::X86CrtThread);
    ghx86::g_x86_sys_dir = savedDirectory;
    std::puts("Packaged x86 CRT distinguished seven fatal paths from ordinary exit(3).");
    return true;
}

// Model a slim USER32 that provides scan-code translation but no key-name
// exports. A second resolver supplies a layout-aware query and a wide label.
static UINT WINAPI FixtureMapKey(UINT code, UINT mode)
{
    if (mode == 0 && code == 'W') return 0x11;
    if (mode == 2 && code == 'W') return 'W';
    if (mode == 3 && code == 0x11) return 'W';
    if (mode == 3 && code == 0x48) return VK_UP;
    if (mode == 3 && code == 0xe048) return VK_UP;
    if (mode == 3 && code == 0xe01d) return VK_RCONTROL;
    return 0;
}

static UINT WINAPI FixtureMapLayout(UINT code, UINT mode, HKL layout)
{
    return code == 0x11 && mode == 3 && (uintptr_t)layout == 0x04090409 ? 'W' : 0;
}

static int WINAPI FixtureWideName(LONG, wchar_t* out, int capacity)
{
    const wchar_t label[] = L"Local";
    const int n = (std::min)(5, capacity - 1);
    std::copy_n(label, n, out);
    out[n] = 0;
    return n;
}

static void* SlimKeyboard(const char*, const char* name)
{
    return strcmp(name, "MapVirtualKeyW") == 0 ? reinterpret_cast<void*>(&FixtureMapKey) : nullptr;
}

static void* LayoutKeyboard(const char* dll, const char* name)
{
    if (strcmp(name, "MapVirtualKeyExW") == 0) return reinterpret_cast<void*>(&FixtureMapLayout);
    if (strcmp(name, "GetKeyNameTextW") == 0) return reinterpret_cast<void*>(&FixtureWideName);
    return SlimKeyboard(dll, name);
}

// The app container can expose a symbol but fail a particular query.
static int WINAPI FailedKeyA(LONG,char*,int) { return 0; }
static int WINAPI FailedKeyW(LONG,wchar_t*,int) { return 0; }
static void* EmptyKeyboard(const char*,const char* name)
{
    if (!strcmp(name,"GetKeyNameTextA")) return reinterpret_cast<void*>(&FailedKeyA);
    if (!strcmp(name,"GetKeyNameTextW")) return reinterpret_cast<void*>(&FailedKeyW);
    return nullptr;
}
static void* WideKeyboard(const char* dll,const char* name)
{
    return !strcmp(name,"GetKeyNameTextA") ? reinterpret_cast<void*>(&FailedKeyA) : LayoutKeyboard(dll,name);
}

static void CheckGuestKeys(ghx86::Machine& machine)
{
    ghx86::KeyboardBeds<SlimKeyboard>::Register(machine.registry);
    auto* page = static_cast<char*>(ghx86::low_reserve(4096));
    assert(page && VirtualAlloc(page, 4096, MEM_COMMIT, PAGE_READWRITE));
    const auto out = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(page));
    auto call = [&](const char* name, std::initializer_list<uint32_t> args) {
        const auto* fn = machine.registry.find("user32.dll", name);
        assert(fn && fn->stack_bytes == args.size() * sizeof(uint32_t));
        return fn->invoke(machine, args.begin());
    };
    assert(call("MapVirtualKeyA", {'W', 0}) == 0x11);
    assert(call("MapVirtualKeyA", {'W', 2}) == 'W');
    assert(call("MapVirtualKeyW", {0xe048, 3}) == VK_UP);
    assert(call("MapVirtualKeyExA", {0x11, 3, 0}) == 'W');
    assert(call("MapVirtualKeyExW", {0x11, 3, 0}) == 'W');
    assert(call("GetKeyNameTextA", {0x00110000, out, 16}) == 1 && !strcmp(page, "W"));
    assert(call("GetKeyNameTextA", {0x00480000, out, 16}) == 5 && !strcmp(page, "Num 8"));
    assert(call("GetKeyNameTextW", {0x01480000, out, 16}) == 2 && !wcscmp((wchar_t*)page, L"Up"));
    assert(call("GetKeyNameTextA", {0x011d0000, out, 16}) == 10 && !strcmp(page, "Right Ctrl"));
    memset(page, 0x55, 16);
    assert(call("GetKeyNameTextA", {0x031d0000, out, 3}) == 2 && !strcmp(page, "Ct") && page[3] == 0x55);
    assert(call("GetKeyNameTextA", {0x00110000, out, 1}) == 0 && !page[0]);
    page[0] = 'X';
    assert(call("GetKeyNameTextA", {0x00110000, out, 0}) == 0 && page[0] == 'X');
    assert(call("GetKeyNameTextW", {0x00110000, 0, 1}) == 0);
    assert(call("GetKeyNameTextA", {0, out, 16}) == 0 && !page[0]);
    using Empty = ghx86::KeyboardBeds<EmptyKeyboard>;
    memset(page, '!', 32);
    assert(Empty::AnsiName(0x00110000,page,8)==1 && !strcmp(page,"W") && page[8]=='!');
    assert(Empty::WideName(0x001c0000,(wchar_t*)page,8)==5 && !wcscmp((wchar_t*)page,L"Enter") && page[16]=='!');
    assert(Empty::AnsiName(0x011d0000,page,8)==7 && !strcmp(page,"Right C"));
    assert(Empty::AnsiName(0x00390000,page,8)==5 && !strcmp(page,"Space"));
    assert(Empty::AnsiName(0x00580000,page,8)==3 && !strcmp(page,"F12"));
    assert(Empty::AnsiName(0x00290000,page,8)==1 && page[0]==0x60 && !page[1]);
    assert(Empty::AnsiName(0x002b0000,page,8)==1 && !strcmp(page,"\\"));
    assert(Empty::AnsiName(0x00350000,page,8)==1 && !strcmp(page,"/"));
    assert(Empty::AnsiName(0x01350000,page,8)==5 && !strcmp(page,"Num /"));
    assert(Empty::AnsiName(0x00590000,page,8)==0 && !page[0]);
    assert(Empty::AnsiName(0x00110000,page,1)==0 && !page[0]);
    assert(ghx86::KeyboardBeds<WideKeyboard>::AnsiName(0x00110000,page,8)==5 && !strcmp(page,"Local"));
    // On a fuller host, prefer the caller's layout and the system's own name.
    using Localized = ghx86::KeyboardBeds<LayoutKeyboard>;
    assert(Localized::Map(0x11, 3, (HKL)(uintptr_t)0x04090409, true, true) == 'W');
    assert(Localized::Map(0x11, 3, nullptr, true, false) == 0);
    memset(page, '!', 16);
    assert(Localized::AnsiName(0x00110000, page, 4) == 3 && !strcmp(page, "Loc") && page[4] == '!');
    VirtualFree(page, 0, MEM_RELEASE);
}

static std::filesystem::path fixtureRoot;
static std::wstring FixtureFile(const wchar_t* guest)
{
    const std::wstring prefix = L"Q:\\fixture\\";
    std::wstring path(guest);
    assert(path.rfind(prefix, 0) == 0);
    return (fixtureRoot / path.substr(prefix.size())).wstring();
}

// Feed the real search implementations a synthetic virtual root and overlay.
// Q:\fixture does not exist on the host; a direct kernel call cannot find it.
static std::wstring MapFindPattern(const wchar_t* path) { return FixtureFile(path); }
static bool GhHideSymbolProbe(const std::wstring&) { return false; }
static void VfsTrace(const char*, const wchar_t*, const std::wstring&) {}
static BOOL Bed_CreateDirectoryW(const wchar_t* path, SECURITY_ATTRIBUTES* security) {
    return CreateDirectoryW(FixtureFile(path).c_str(), security);
}
static DWORD Bed_GetFileAttributesW(const wchar_t* path) {
    return GetFileAttributesW(FixtureFile(path).c_str());
}
static BOOL Bed_GetFileAttributesExW(const wchar_t* path, GET_FILEEX_INFO_LEVELS level, void* data) {
    return GetFileAttributesExW(FixtureFile(path).c_str(), level, data);
}
static std::wstring fixtureCwd = L"Q:\\fixture";
static BOOL Bed_SetCurrentDirectoryW(const wchar_t* path) {
    fixtureCwd = path;
    return TRUE;
}
template<class Char>
static DWORD FixtureDirectory(DWORD count, Char* dst) {
    if (count <= fixtureCwd.size()) return static_cast<DWORD>(fixtureCwd.size() + 1);
    for (size_t i = 0; i <= fixtureCwd.size(); ++i) dst[i] = static_cast<Char>(fixtureCwd[i]);
    return static_cast<DWORD>(fixtureCwd.size());
}
static DWORD Bed_GetCurrentDirectoryW(DWORD count, LPWSTR dst) { return FixtureDirectory(count, dst); }
static DWORD Bed_GetCurrentDirectoryA(DWORD count, LPSTR dst) { return FixtureDirectory(count, dst); }
static DWORD Bed_GetFullPathNameW(LPCWSTR path, DWORD count, LPWSTR dst, LPWSTR* part) {
    const auto full = std::filesystem::path(fixtureCwd) / path;
    return GetFullPathNameW(full.c_str(), count, dst, part);
}
static DWORD Bed_GetFullPathNameA(LPCSTR path, DWORD count, LPSTR dst, LPSTR* part) {
    const auto full = std::filesystem::path(fixtureCwd) / path;
    return GetFullPathNameA(full.string().c_str(), count, dst, part);
}
static bool WriteGuestPointer(uint32_t slot, uint64_t pointer, const char*) {
    assert(slot && pointer <= UINT32_MAX);
    *reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(slot)) = static_cast<uint32_t>(pointer);
    return true;
}
static HANDLE GhModOvlFind(const wchar_t* pattern, FINDEX_INFO_LEVELS level, WIN32_FIND_DATAW* first) {
    if (std::wcscmp(pattern, L"Q:\\fixture\\merged\\*.node")) return nullptr;
    std::vector<WIN32_FIND_DATAW> rows;
    assert(ghovl::Merge((fixtureRoot / L"graphs").wstring(), (fixtureRoot / L"overlay").wstring(),
                        L"*.node", level, rows));
    return ghovl::Open(std::move(rows), first);
}
#include "gh_vfs_find.h"
#include "x86/gh_x86_file_search.h"

static SECURITY_ATTRIBUTES* NoAttributes(uint32_t address) { assert(address == 0); return nullptr; }

static void CheckGuestDirectorySearch(ghx86::Machine& machine)
{
    namespace fs = std::filesystem;
    fixtureRoot = fs::temp_directory_path() /
        (L"nexia-x86-search-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    assert(fs::create_directory(fixtureRoot));
    auto* page = static_cast<char*>(ghx86::low_reserve(4096));
    assert(page && VirtualAlloc(page, 4096, MEM_COMMIT, PAGE_READWRITE));
    const auto addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(page));
    auto path = [&](const char* suffix) {
        const auto guest = std::string("Q:\\fixture\\") + suffix;
        assert(guest.size() + 1 <= 512);
        std::memcpy(page, guest.c_str(), guest.size() + 1);
        assert(MultiByteToWideChar(CP_ACP, 0, page, -1, reinterpret_cast<wchar_t*>(page + 512), 256));
    };
    ghx86::RegisterFileSearchBeds<NoAttributes>(machine.registry);
    ghx86::RegisterDirectoryPathBeds<true, WriteGuestPointer>(machine.registry);
    ghx86::ThunkRegistry scratch;
    ghx86::RegisterDirectoryPathBeds<false, WriteGuestPointer>(scratch);
    assert(!scratch.find("kernel32.dll", "GetCurrentDirectoryA"));
    assert(!scratch.find("kernel32.dll", "SetCurrentDirectoryW"));
    assert(scratch.find("kernel32.dll", "GetFullPathNameA"));
    auto call = [&](const char* name, std::initializer_list<uint32_t> args) {
        const auto* api = machine.registry.find("kernel32.dll", name);
        assert(api && api->stack_bytes == args.size() * 4);
        return static_cast<uint32_t>(api->invoke(machine, args.begin()));
    };
    path("graphs");
    assert(call("CreateDirectoryA", {addr, 0}) && fs::is_directory(fixtureRoot / L"graphs"));
    path("overlay");
    assert(call("CreateDirectoryW", {addr + 512, 0}) && fs::is_directory(fixtureRoot / L"overlay"));
    std::ofstream(fixtureRoot / L"graphs/a.node") << "one";
    std::ofstream(fixtureRoot / L"graphs/b.node") << "two";
    std::ofstream(fixtureRoot / L"overlay/c.node") << "three";
    const auto hostCwd = fs::current_path();
    for (bool wide : {false, true}) {
        const auto set = wide ? "SetCurrentDirectoryW" : "SetCurrentDirectoryA";
        const auto get = wide ? "GetCurrentDirectoryW" : "GetCurrentDirectoryA";
        const auto full = wide ? "GetFullPathNameW" : "GetFullPathNameA";
        const auto input = wide ? addr + 512 : addr;
        const auto output = addr + 1024;
        path("graphs");
        assert(call(set, {input}) && fixtureCwd == L"Q:\\fixture\\graphs");
        path("missing");
        assert(!call(set, {input}) && fixtureCwd == L"Q:\\fixture\\graphs");
        assert(call(get, {0, 0}) == fixtureCwd.size() + 1);
        assert(call(get, {256, output}) == fixtureCwd.size());
        if (wide) assert(!wcscmp((wchar_t*)(page + 1024), L"Q:\\fixture\\graphs"));
        else assert(!strcmp(page + 1024, "Q:\\fixture\\graphs"));
        std::strcpy(page, "a.node");
        std::wcscpy((wchar_t*)(page + 512), L"a.node");
        auto* part = reinterpret_cast<uint32_t*>(page + 2048);
        part[0] = part[1] = 0x5a5a5a5a;
        const auto chars = static_cast<uint32_t>(fixtureCwd.size() + 1 + strlen("a.node"));
        assert(call(full, {input, 1, output, addr + 2048}) == chars + 1 && part[0] == 0x5a5a5a5a);
        assert(call(full, {input, 256, output, addr + 2048}) == chars);
        assert(part[0] == output + (fixtureCwd.size() + 1) * (wide ? sizeof(wchar_t) : 1));
        assert(part[1] == 0x5a5a5a5a);
        assert(call(wide ? "GetFileAttributesW" : "GetFileAttributesA", {output}) != INVALID_FILE_ATTRIBUTES);
        path("overlay");
        assert(call(set, {input}) && fixtureCwd == L"Q:\\fixture\\overlay");
    }
    assert(fs::current_path() == hostCwd);
    path("graphs\\a.node");
    const auto attributes = call("GetFileAttributesA", {addr});
    assert(attributes != INVALID_FILE_ATTRIBUTES && attributes == call("GetFileAttributesW", {addr + 512}));
    for (bool wide : {false, true}) {
        assert(call(wide ? "GetFileAttributesExW" : "GetFileAttributesExA",
                    {wide ? addr + 512 : addr, GetFileExInfoStandard, addr + 1024}));
        assert(reinterpret_cast<WIN32_FILE_ATTRIBUTE_DATA*>(page + 1024)->nFileSizeLow == 3);
        for (bool extended : {false, true}) for (bool merged : {false, true}) {
            path(merged ? "merged\\*.node" : "graphs\\*.node");
            const uint32_t name = wide ? addr + 512 : addr;
            const uint32_t data = addr + 1024;
            uint32_t token = extended
                ? call(wide ? "FindFirstFileExW" : "FindFirstFileExA",
                       {name, FindExInfoBasic, data, FindExSearchNameMatch, 0, 0})
                : call(wide ? "FindFirstFileW" : "FindFirstFileA", {name, data});
            assert(token != UINT32_MAX && (token & 0xffff0000u) == ghx86::Machine::kHostHandleTag);
            std::set<std::wstring> names;
            do {
                if (wide) assert(names.insert(reinterpret_cast<WIN32_FIND_DATAW*>(page + 1024)->cFileName).second);
                else {
                    const std::string found = reinterpret_cast<WIN32_FIND_DATAA*>(page + 1024)->cFileName;
                    assert(names.emplace(found.begin(), found.end()).second);
                }
            } while (call(wide ? "FindNextFileW" : "FindNextFileA", {token, data}));
            assert(GetLastError() == ERROR_NO_MORE_FILES);
            std::set<std::wstring> expected{L"a.node", L"b.node"};
            if (merged) expected.insert(L"c.node");
            assert(names == expected && call("FindClose", {token}));
            assert(!call("FindClose", {token}) && GetLastError() == ERROR_INVALID_HANDLE);
        }
        path("graphs\\a.node");
    }
    path("graphs\\missing.*");
    assert(call("FindFirstFileA", {addr, addr + 1024}) == UINT32_MAX);
    assert(GetLastError() == ERROR_FILE_NOT_FOUND);
    assert(ghovl::H().live.empty());
    std::puts("x86 mapped graph directory creation, attributes, and ANSI/wide wildcard enumeration passed");
    VirtualFree(page, 0, MEM_RELEASE);
    assert(fs::remove_all(fixtureRoot) == 6);
}

static void CheckGuestConfigCommit(ghx86::Machine& machine)
{
    namespace fs = std::filesystem;
    fixtureRoot = fs::temp_directory_path() /
        (L"nexia-x86-commit-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    assert(fs::create_directory(fixtureRoot));
    const auto source = fixtureRoot / L"bindings.tmp", destination = fixtureRoot / L"bindings.cfg";
    const auto backup = fixtureRoot / L"previous.cfg";
    std::ofstream(source) << '1';
    std::ofstream(destination) << '0';

    // Place both encodings at actual 32-bit guest addresses. Exercise the same
    // registrations and stack layouts that win32 imports and the guest CRT use.
    auto* page = static_cast<char*>(ghx86::low_reserve(4096));
    assert(page && VirtualAlloc(page, 4096, MEM_COMMIT, PAGE_READWRITE));
    auto address = [page](size_t offset) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(page + offset)); };
    auto store = [page](size_t offset, const auto& path) { std::memcpy(page + offset, path, sizeof(path)); };
    store(0, "Q:\\fixture\\bindings.tmp");
    store(256, "Q:\\fixture\\bindings.cfg");
    store(512, "Q:\\fixture\\previous.cfg");
    store(768, L"Q:\\fixture\\bindings.tmp");
    store(1024, L"Q:\\fixture\\bindings.cfg");
    store(1280, L"Q:\\fixture\\pr\u00e9vious.cfg");

    ghx86::FileCommitBeds<FixtureFile>::Register(machine.registry);
    auto call = [&](const char* name, std::initializer_list<uint32_t> args) {
        const auto* api = machine.registry.find("kernel32.dll", name);
        assert(api && api->stack_bytes == args.size() * 4);
        return api->invoke(machine, args.begin()) != 0;
    };
    assert(!call("MoveFileExA", {address(0), address(256), MOVEFILE_COPY_ALLOWED}));
    assert(std::ifstream(destination).get() == '0' && fs::exists(source));
    assert(call("MoveFileExA", {address(0), address(256), MOVEFILE_REPLACE_EXISTING}));
    assert(std::ifstream(destination).get() == '1' && !fs::exists(source));
    assert(!call("MoveFileExW", {address(768), address(1024), MOVEFILE_REPLACE_EXISTING}));
    assert(GetLastError() == ERROR_FILE_NOT_FOUND && std::ifstream(destination).get() == '1');

    std::ofstream(source) << '2';
    assert(call("ReplaceFileA", {address(256), address(0), address(512), 0, 0, 0}));
    assert(std::ifstream(destination).get() == '2' && std::ifstream(backup).get() == '1');
    assert(call("MoveFileA", {address(512), address(0)}));
    assert(call("ReplaceFileW", {address(1024), address(768), address(1280), 0, 0, 0}));
    assert(std::ifstream(destination).get() == '1');
    assert(std::ifstream(fixtureRoot / L"pr\u00e9vious.cfg").get() == '2');
    assert(call("MoveFileW", {address(1280), address(768)}));
    assert(call("ReplaceFileW", {address(1024), address(768), 0, 0, 0, 0}));
    assert(std::ifstream(destination).get() == '2');
    assert(!call("MoveFileExA", {address(256), 0, MOVEFILE_REPLACE_EXISTING}));
    assert(fs::exists(destination));
    VirtualFree(page, 0, MEM_RELEASE);
    assert(fs::remove_all(fixtureRoot) == 2);
}

static void CheckBoundedTeardown()
{
    struct Worker { HANDLE own; };
    struct Session { std::mutex gil; std::vector<Worker*> live; } session;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE resume = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    assert(ready && resume);
    std::thread worker([&] {
        std::lock_guard<std::mutex> lock(session.gil);
        SetEvent(ready);
        WaitForSingleObject(resume, INFINITE);
    });
    assert(WaitForSingleObject(ready, 5000) == WAIT_OBJECT_0);
    assert(!ghx86::WaitForNativeThreads(session, 20)); // worker owns the lock
    SetEvent(resume);
    worker.join();
    ResetEvent(resume);
    Worker waiting{resume};
    session.live.push_back(&waiting);
    assert(!ghx86::WaitForNativeThreads(session, 20)); // a waiting worker stays alive
    SetEvent(resume);
    assert(ghx86::WaitForNativeThreads(session, 20));
    CloseHandle(ready);
    CloseHandle(resume);
}

static void CheckGuestProcessExit()
{
    ghx86::Machine machine;
    ghx86::RegisterGuestProcessExit(machine.registry);
    const auto* call = machine.registry.find("kernel32.dll", "TerminateProcess");
    assert(call && call->stack_bytes == 8);
    uint32_t args[] = {0, 3};
    assert(!call->invoke(machine, args) && !machine.exit_requested);
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    assert(event);
    args[0] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(event));
    assert(!call->invoke(machine, args) && !machine.exit_requested);
    CloseHandle(event);
    HANDLE self = nullptr;
    assert(DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(),
                           &self, 0, FALSE, DUPLICATE_SAME_ACCESS));
    args[0] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(self));
    assert(call->invoke(machine, args) && machine.exit_requested && machine.exit_code == 3);
    CloseHandle(self);
    machine.exit_requested = false;
    args[0] = 0xffffffffu;
    args[1] = 0;
    assert(call->invoke(machine, args) && machine.exit_requested && machine.exit_code == 0);
}

// A synthetic Machine with a bounded byte array and local functions. No guest program is loaded.
int wmain(int argc, wchar_t** argv)
{
    ghx86::Machine machine;
    CheckGuestDirectorySearch(machine);
    CheckGuestConfigCommit(machine);
    CheckGuestKeys(machine);
    CheckGuestProcessExit();
    CheckBoundedTeardown();
    auto reason = ghx86::Machine::CallFailure::PointerWidth;
    assert(!machine.dispatch_hostcall(&reason) && reason == ghx86::Machine::CallFailure::Frame);
    machine.thunks.emplace_back();
    assert(!machine.dispatch_hostcall(&reason) && reason == ghx86::Machine::CallFailure::MissingImport);
    auto& slot = machine.thunks.back();
    ghx86::HostFn api;
    api.name = "LocalTest";
    api.dll = "fixture";
    api.invoke = [](ghx86::Machine&, const uint32_t*) -> uint64_t { return 1ull << 32; };
    api.returns_pointer = true;
    slot.fn = &api;
    uint32_t frame[2] = {0, 0};
    machine.cpu.mem_base = reinterpret_cast<uintptr_t>(frame);
    machine.cpu.mem_limit = sizeof(frame);
    machine.cpu.mem_low = 0;
    machine.cpu.gpr[ghx86::REG_ESP] = 4;
    assert(!machine.dispatch_hostcall(&reason) && reason == ghx86::Machine::CallFailure::Frame);
    machine.cpu.gpr[ghx86::REG_ESP] = 0;
    assert(!machine.dispatch_hostcall(&reason) && reason == ghx86::Machine::CallFailure::PointerWidth);
    api.returns_pointer = false;
    assert(machine.dispatch_hostcall(&reason));
    auto& library = machine.dlls.emplace_back();
    library.name = "fixture.dll";
    library.base = 0x10000;
    library.exports.push_back({"", 0x2410, 42, ""});
    library.exports.push_back({"_Fixture", 0x3700, 43, ""});
    ghx86::Pe32Import dependency{};
    dependency.ordinal = 42;
    assert(machine.resolve_for_module("fixture.dll", "#42", dependency) == 0x12410);
    dependency.name = "_Fixture";
    assert(machine.resolve_for_module("fixture.dll", "Fixture", dependency) == 0x13700);
    auto& forwarder = machine.dlls.emplace_back();
    forwarder.exports.push_back({"Ordinal", 0, 15, "FIXTURE.#42"});
    forwarder.exports.push_back({"Named", 0, 16, "FIXTURE._Fixture"});
    forwarder.exports.push_back({"Missing", 0, 17, "FIXTURE.#99"});
    forwarder.exports.push_back({"Bad", 0, 18, "FIXTURE.#65536"});
    forwarder.exports.push_back({"Mixed", 0, 19, "FIXTURE.#42a"});
    assert(machine.export_addr(forwarder, "Ordinal", 0) == 0x12410);
    assert(machine.export_addr(forwarder, "Named", 0) == 0x13700);
    assert(machine.export_addr(forwarder, "Missing", 0) == 0);
    assert(machine.export_addr(forwarder, "Bad", 0) == 0);
    assert(machine.export_addr(forwarder, "Mixed", 0) == 0);
    if (argc > 1 && (argc != 3 || !CheckPackagedCrt(argv[1], argv[2]))) return 1;
    puts("native dispatch, ordinal resolution, keyboard query ABI and atomic configuration overwrites passed");
}
