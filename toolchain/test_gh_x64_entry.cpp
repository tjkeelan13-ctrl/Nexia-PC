// Exercise Windows first-chance dispatch with source-built guest callbacks.
#include "gh_x64_entry.h"
#include "gh_read_fault.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <thread>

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

int wmain(int argc, wchar_t** argv)
{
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
