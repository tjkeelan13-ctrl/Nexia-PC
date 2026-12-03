// A 32-bit guest shares the launcher's OS process. Even a real duplicate of
// its current-process handle must take the session exit path.
#pragma once
#include "gh_x86_win.h"

namespace ghx86 {

inline bool GuestProcessTarget(uint32_t value)
{
    if (value == 0xffffffffu) return true;
    const HANDLE handle = reinterpret_cast<HANDLE>(static_cast<intptr_t>(static_cast<int32_t>(value)));
    using Compare = BOOL (WINAPI*)(HANDLE, HANDLE);
    static const auto compare = reinterpret_cast<Compare>(GetProcAddress(
        GetModuleHandleW(L"kernelbase.dll"), "CompareObjectHandles"));
    if (value && compare && compare(handle, GetCurrentProcess())) return true;
    if (value && GetProcessId(handle) == GetCurrentProcessId()) return true;
    SetLastError(value ? ERROR_ACCESS_DENIED : ERROR_INVALID_HANDLE);
    return false;
}

// Called after the exit signal prevents new threads from joining. Synchronize
// once with thread creation before reading the final roster. The lock and all
// thread waits share one deadline; a stalled host call retains its resources.
template<class Session>
bool WaitForNativeThreads(Session& session, DWORD graceMs)
{
    const ULONGLONG deadline = GetTickCount64() + graceMs;
    while (!session.gil.try_lock()) {
        if (GetTickCount64() >= deadline) return false;
        Sleep(5);
    }
    session.gil.unlock();
    for (const auto* thread : session.live) {
        if (!thread->own) continue;
        const ULONGLONG now = GetTickCount64();
        if (WaitForSingleObject(thread->own, now < deadline ? static_cast<DWORD>(deadline - now) : 0)
            != WAIT_OBJECT_0) return false;
    }
    return true;
}

inline void RegisterGuestProcessExit(ThunkRegistry& registry)
{
    GH_X86_BED(registry, "kernel32.dll", "TerminateProcess", 8,
        [](Machine& machine, const uint32_t* args) -> uint64_t {
            if (!GuestProcessTarget(args[0])) return FALSE;
            machine.exit_code = args[1];
            machine.exit_requested = true;
            return TRUE;
        });
}

} // namespace ghx86
