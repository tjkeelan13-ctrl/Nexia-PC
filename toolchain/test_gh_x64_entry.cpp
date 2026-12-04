// Exercise Windows first-chance dispatch with source-built guest callbacks.
#include "gh_x64_entry.h"
#include "gh_guest_quiescence.h"
#include "gh_window_properties.h"
#include "gh_window_creation.h"
#include "gh_read_fault.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <thread>

#pragma comment(lib, "user32.lib")

using ghsession::Reason;

static LONG observed = 0;
static LONG CALLBACK Observe(EXCEPTION_POINTERS* ep)
{
    if (ghentry::DeferToGuest(ep->ExceptionRecord->ExceptionCode))
        InterlockedIncrement(&observed);
    return EXCEPTION_CONTINUE_SEARCH;
}

__declspec(noinline) static int Raise(void*)
{
    const ULONG_PTR info[2] = {1, 0};
    RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 2, info);
    return 0;
}

static int GuestHandles(void*)
{
    __try {
        return Raise(nullptr);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ?
                EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return 42;
    }
}

static int CheckThreadScope(void*)
{
    assert(ghentry::DeferToGuest(EXCEPTION_ACCESS_VIOLATION));
    assert(!ghentry::DeferToGuest(EXCEPTION_STACK_OVERFLOW));
    std::thread other([] { assert(!ghentry::DeferToGuest(EXCEPTION_ACCESS_VIOLATION)); });
    other.join();
    return 0;
}

static void CheckDiagnosticReads()
{
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const size_t page = info.dwPageSize;
    auto* pages = static_cast<uint8_t*>(VirtualAlloc(nullptr, 2 * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    assert(pages);
    pages[page - 1] = 42;
    DWORD old = 0;
    assert(VirtualProtect(pages, page, PAGE_EXECUTE_READ, &old));
    assert(VirtualProtect(pages + page, page, PAGE_NOACCESS, &old));
    uint8_t out[16]{};
    const auto edge = reinterpret_cast<uintptr_t>(pages + page - 1);
    assert(ghentry::CopyCodeBytes(edge, out, sizeof(out)) == 1 && out[0] == 42);
    SetLastError(ERROR_ALREADY_EXISTS);
    assert(!ghentry::CopyCodeBytes(edge + 1, out, sizeof(out)));
    assert(GetLastError() == ERROR_ALREADY_EXISTS);
    assert(VirtualProtect(pages, page, PAGE_EXECUTE_READ | PAGE_GUARD, &old));
    assert(!ghentry::CopyCodeBytes(edge, out, sizeof(out)));
    uintptr_t word = 99;
    assert(!ghentry::ReadDiagnosticWord(edge + 1, 0, word)); // NOACCESS
    assert(!ghentry::ReadDiagnosticWord(reinterpret_cast<uintptr_t>(pages), 0, word)); // guard
    MEMORY_BASIC_INFORMATION after{};
    assert(VirtualQuery(pages, &after, sizeof(after)) && (after.Protect & PAGE_GUARD));
    assert(VirtualProtect(pages, page, PAGE_READONLY, &old));
    assert(!ghentry::ReadDiagnosticWord(edge, 0, word)); // crosses the readable region
    assert(!ghentry::ReadDiagnosticWord(UINTPTR_MAX - 3, 8, word));
    assert(!ghentry::ReadDiagnosticWord(0, 0, word) && word == 99);
    assert(VirtualFree(pages, 0, MEM_RELEASE));

    // Resolve a Windows import only when its real unwind entry owns the site.
    const void* fn = reinterpret_cast<const void*>(&Raise);
    assert(ghentry::FunctionStart(static_cast<const uint8_t*>(fn) + 1) == fn);
}

static void CheckDiagnosticWordCopies()
{
    uintptr_t values[] = {11, 42};
    const auto base = reinterpret_cast<uintptr_t>(values);
    for (bool success : {false, true}) {
        for (SIZE_T count : {SIZE_T{0}, sizeof(uintptr_t) - 1, sizeof(uintptr_t)}) {
            uintptr_t result = 99;
            bool called = false;
            const auto read = [&](HANDLE process, LPCVOID source, LPVOID dest, SIZE_T size, SIZE_T* copied) {
                called = true;
                assert(process == GetCurrentProcess() && source == &values[1] && size == sizeof(result));
                memcpy(dest, source, count);
                *copied = count;
                SetLastError(ERROR_PARTIAL_COPY);
                return success;
            };
            const bool complete = success && count == sizeof(result);
            SetLastError(ERROR_ALREADY_EXISTS);
            assert(ghentry::ReadDiagnosticWord(base, sizeof(result), result, read) == complete);
            assert(GetLastError() == ERROR_ALREADY_EXISTS && called);
            assert(result == (complete ? 42 : 99));
        }
    }
    uintptr_t result = 0;
    SetLastError(ERROR_ALREADY_EXISTS);
    assert(ghentry::ReadDiagnosticWord(base, sizeof(result), result) && result == 42);
    assert(GetLastError() == ERROR_ALREADY_EXISTS);
}

static void CheckMappedCookie()
{
    alignas(8) uint8_t image[512]{};
    IMAGE_NT_HEADERS64 nt{};
    nt.OptionalHeader.ImageBase = 0x140000000; // deliberately relocated
    nt.OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG];
    dir.VirtualAddress = 24;
    dir.Size = sizeof(IMAGE_LOAD_CONFIG_DIRECTORY64);
    auto* config = reinterpret_cast<IMAGE_LOAD_CONFIG_DIRECTORY64*>(image + dir.VirtualAddress);
    config->Size = dir.Size;
    config->SecurityCookie = reinterpret_cast<uintptr_t>(image + sizeof(image) - 8);
    assert(ghentry::ImageCookie(image, sizeof(image), nt) == reinterpret_cast<uint64_t*>(image + 504));
    ++config->SecurityCookie;
    assert(!ghentry::ImageCookie(image, sizeof(image), nt));
    config->SecurityCookie = nt.OptionalHeader.ImageBase + 504; // stale preferred address
    assert(!ghentry::ImageCookie(image, sizeof(image), nt));
    dir.Size = offsetof(IMAGE_LOAD_CONFIG_DIRECTORY64, SecurityCookie);
    assert(!ghentry::ImageCookie(image, sizeof(image), nt));
}

static DWORD WINAPI AwaitExit(void* gate)
{
    return WaitForSingleObject(static_cast<HANDLE>(gate), INFINITE) == WAIT_OBJECT_0 ? 17 : 1;
}

static const HWND fixtureWindow = reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x417));
static ghwndprops::Store fixtureProps;

// A GLFW 3.1 style class reserves a pointer at offset 0 and a LONG after
// it. The first focus message reads the pointer set during WM_NCCREATE.
static void CheckWindowCreation()
{
    ghwincreate::MainExtra extra;
    struct Engine { bool focused = false; } engine;
    CREATESTRUCTW cs{};
    cs.lpCreateParams = &engine;
    const LONG tail = 23;
    const auto width = static_cast<int>(sizeof(LONG_PTR) + sizeof(tail));
    const auto send = [&](UINT message, LPARAM param) -> LRESULT {
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<const CREATESTRUCTW*>(param);
            const LONG_PTR context = reinterpret_cast<LONG_PTR>(create->lpCreateParams);
            assert(extra.Access<LONG_PTR>(0, &context) == 0);
            return TRUE;
        }
        if (message == WM_CREATE)
            assert(extra.Access<LONG>(sizeof(LONG_PTR), &tail) == 0);
        if (message == WM_SETFOCUS) {
            const auto saved = extra.Access<LONG_PTR>(0);
            assert(saved == reinterpret_cast<LONG_PTR>(&engine));
            reinterpret_cast<Engine*>(saved)->focused = true;
        }
        return 0;
    };
    assert(extra.Begin(width));
    assert(ghwincreate::NotifyCreate(cs, send));
    send(WM_SETFOCUS, 0);
    assert(engine.focused && extra.Access<LONG>(sizeof(LONG_PTR)) == tail);
    assert(extra.Access<LONG_PTR>(sizeof(LONG_PTR)) == 0 && GetLastError() == ERROR_INVALID_INDEX);
    assert(extra.BeginDestroy() && !extra.BeginDestroy());
    extra.Clear();
    assert(extra.Begin(width));
    assert(extra.Access<LONG_PTR>(0) == 0 && extra.Access<LONG>(sizeof(LONG_PTR)) == 0);
    extra.Clear();

    for (const auto refuse : {WM_NCCREATE, WM_CREATE}) {
        std::vector<UINT> messages;
        assert(!ghwincreate::NotifyCreate(cs, [&](UINT msg, LPARAM) -> LRESULT {
            messages.push_back(msg);
            if (msg == WM_NCCREATE) return msg == refuse ? FALSE : TRUE;
            return msg == refuse ? -1 : 0;
        }));
        const std::vector<UINT> expected = refuse == WM_NCCREATE
            ? std::vector<UINT>{WM_NCCREATE, WM_NCDESTROY}
            : std::vector<UINT>{WM_NCCREATE, WM_CREATE, WM_DESTROY, WM_NCDESTROY};
        assert(messages == expected);
    }
    std::puts("x64 creation callback, engine pointer on first focus, LONG width and refusal passed");
}

static void CheckWindowProperties()
{
    using Wide = ghwndprops::Beds<wchar_t, fixtureWindow, fixtureProps>;
    using Ansi = ghwndprops::Beds<char, fixtureWindow, fixtureProps>;
    using ghwndprops::Operation;
    int engineContext = 0;
    HANDLE context = &engineContext;
    assert(!Wide::Read<Operation::Get>(fixtureWindow, L"window context"));
    assert(Ansi::Set(fixtureWindow, "Window Context", context));
    assert(Wide::Read<Operation::Get>(fixtureWindow, L"window context") == context);
    assert(Wide::Set(fixtureWindow, reinterpret_cast<const wchar_t*>(42), context));
    assert(Ansi::Read<Operation::Remove>(fixtureWindow, reinterpret_cast<const char*>(42)) == context);
    assert(!Wide::Read<Operation::Get>(fixtureWindow, reinterpret_cast<const wchar_t*>(42)));
    assert(!Wide::Set(fixtureWindow, nullptr, context));
    assert(!Wide::Set(fixtureWindow, std::wstring(256, L'x').c_str(), context));
    // A console test starts before any USER32 call has connected its thread
    // to a window station. A real window owner already has this connection.
    MSG msg{};
    PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
    const ATOM atom = GlobalAddAtomW(L"NexiaWindowFixture");
    if (!atom) std::fprintf(stderr, "GlobalAddAtomW failed, Win32 error %lu\n", GetLastError());
    assert(atom);
    const BOOL stored = Wide::Set(fixtureWindow, MAKEINTRESOURCEW(atom), context);
    if (!stored) std::fprintf(stderr, "SetPropW on named atom failed, Win32 error %lu\n", GetLastError());
    assert(stored);
    assert(Ansi::Read<Operation::Remove>(fixtureWindow, "nexiawindowfixture") == context);
    GlobalDeleteAtom(atom);
    assert(Ansi::Read<Operation::Remove>(fixtureWindow, "WINDOW CONTEXT") == context);
    assert(!Wide::Read<Operation::Get>(fixtureWindow, L"window context"));
    assert(Wide::Set(fixtureWindow, L"session", context));
    fixtureProps.Clear();
    assert(!Wide::Read<Operation::Get>(fixtureWindow, L"session"));
}

static void CheckRetirement()
{
    ghthread::GuestStarts ledger;
    {
        ghthread::GuestStarts::Start running(ledger);
        assert(running && !ledger.CloseStarts());
        ghthread::GuestStarts::Start late(ledger);
        assert(!late);
    }
    ledger.Reset();
    HANDLE release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD id = 0;
    HANDLE original = CreateThread(nullptr, 0, AwaitExit, release, 0, &id);
    assert(original);
    ledger.Note(original, id);
    CloseHandle(original); // the game owns this handle and may immediately close it
    assert(ledger.OwnsLive(id) && ledger.CloseStarts());
    assert(SetEvent(release));
    const auto until = GetTickCount64() + 5000;
    while (ledger.OwnsLive(id) && GetTickCount64() < until) Sleep(1);
    assert(!ledger.OwnsLive(id) && !ledger.OwnsLive(0));
    ledger.Reset();
    CloseHandle(release);
    for (int mode = 0; mode < 4; ++mode) {
        HANDLE gate = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        assert(gate);
        DWORD tid = 0;
        HANDLE worker = CreateThread(nullptr, 0, AwaitExit, gate, 0, &tid);
        assert(worker);
        ghthread::ExitCandidate threads[] = {{tid, worker, mode != 3}, {0, nullptr, false}};
        unsigned probes = 0;
        auto result = ghthread::FreezeForUnmap({threads, mode == 2 ? 2u : 1u},
            [](HANDLE) { return ghthread::Inspection{}; },
            [&] { ++probes; return mode == 0; }, [](unsigned) {});
        assert(result.safe == (mode == 0));
        assert(probes == (mode == 0 ? 1u : mode == 1 ? 12u : 0u));
        assert(SetEvent(gate));
        if (result.safe) {
            assert(result.held == 1 && WaitForSingleObject(worker, 10) == WAIT_TIMEOUT);
            assert(ResumeThread(worker) == 1);
        } else {
            assert(result.held == 0 && !threads[0].held);
        }
        assert(WaitForSingleObject(worker, 5000) == WAIT_OBJECT_0);
        DWORD exit = 0;
        assert(GetExitCodeThread(worker, &exit) && exit == 17);
        CloseHandle(gate);
        CloseHandle(worker);
    }
}

int wmain(int argc, wchar_t** argv)
{
    CheckWindowCreation();
    CheckWindowProperties();
    CheckRetirement();
    CheckDiagnosticReads();
    CheckDiagnosticWordCopies();
    CheckMappedCookie();
    if (argc > 1) {
        HMODULE probe = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        assert(probe);
        const auto create = reinterpret_cast<HGLRC(WINAPI*)(HDC)>(GetProcAddress(probe, "wglCreateContext"));
        const auto take = reinterpret_cast<BOOL(WINAPI*)()>(GetProcAddress(probe, "NexiaTakeFailedGlContext"));
        assert(create && take && !take());
        assert(!create(nullptr) && take() && !take());
        FreeLibrary(probe);
    }
    assert(ghentry::ReadComponent(L"C:/Games/LIBCOCOS2D.DLL") == Reason::ReadGameEngine);
    assert(ghentry::ReadComponent(L"X:\\library\\fmod.dll") == Reason::ReadAudioLibrary);
    assert(ghentry::ReadComponent(L"opengl32.dll") == Reason::ReadGraphicsLibrary);
    assert(ghentry::ReadComponent(L"ntdll.dll") == Reason::ReadSystemLibrary);
    assert(ghentry::ReadComponent(L"steam_api64.dll") == Reason::ReadSteamLibrary);
    assert(ghentry::ReadComponent(L"opengl32.dll.bak") == Reason::AccessRead);
    assert(ghentry::ReadComponent(L"user-plugin.dll") == Reason::AccessRead);
    const auto observer = AddVectoredExceptionHandler(1, Observe);
    assert(observer);
    ghentry::Fault fault;
    int rc = -1;
    assert(ghentry::Call(GuestHandles, nullptr, 0, 0, rc, fault));
    assert(rc == 42 && observed == 1 && fault.code == 0);
    assert(!ghentry::Call(Raise, nullptr, 0, 0, rc, fault));
    assert(static_cast<DWORD>(rc) == EXCEPTION_ACCESS_VIOLATION);
    assert(fault.code == EXCEPTION_ACCESS_VIOLATION && fault.reason == Reason::AccessWrite);
    assert(observed == 2 && !ghentry::DeferToGuest(EXCEPTION_ACCESS_VIOLATION));
    assert(ghentry::Call(CheckThreadScope, nullptr, 0, 0, rc, fault) && rc == 0);
    assert(RemoveVectoredExceptionHandler(observer));

    EXCEPTION_RECORD record{};
    record.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
    record.NumberParameters = 2;
    // The main-image label follows the faulting instruction, never the data address.
    const auto reason = [&](uintptr_t site, uintptr_t base, size_t size, ULONG_PTR operation) {
        record.ExceptionAddress = reinterpret_cast<void*>(site);
        record.ExceptionInformation[0] = operation;
        record.ExceptionInformation[1] = 4096;
        ghentry::Capture(record, base, size, fault);
        return fault.reason;
    };
    assert(reason(4096, 4096, 64, 0) == Reason::MainImageAccessRead);
    assert(reason(4159, 4096, 64, 1) == Reason::MainImageAccessWrite);
    assert(reason(4110, 4096, 64, 8) == Reason::MainImageAccessExecute);
    assert(reason(4160, 4096, 64, 0) == Reason::AccessRead);
    assert(reason(4095, 4096, 64, 1) == Reason::AccessWrite);
    assert(reason(0, 0, 0, 8) == Reason::AccessExecute);
    assert(reason(0, (std::numeric_limits<uintptr_t>::max)() - 2, 4, 0) == Reason::AccessRead);
    assert(reason(4096, 4096, 64, 2) == Reason::GuestException);
    record.NumberParameters = 1;
    assert(reason(4096, 4096, 64, 0) == Reason::GuestException);
    record.NumberParameters = 2;
    record.ExceptionCode = EXCEPTION_IN_PAGE_ERROR;
    assert(reason(4096, 4096, 64, 0) == Reason::GuestException);
    std::puts("x64 guarded startup, guest-handled faults and terminal fault categories passed");
}
