// The guest gets normal SEH dispatch on its main thread. If its handlers
// decline the exception, the launcher's outer guard retains a bounded reason.
#pragma once
#include "gh_session_outcome.h"
#include <windows.h>

namespace ghentry {

inline thread_local bool guarded = false;

inline bool DeferToGuest(DWORD code) noexcept
{
    return guarded && code == EXCEPTION_ACCESS_VIOLATION;
}

struct Fault {
    DWORD code = 0;
    ghsession::Reason reason = ghsession::Reason::GuestException;
    const void* readInstruction = nullptr; // Only used after unwind to identify a fixed component class.
};

inline LONG Capture(const EXCEPTION_RECORD& record, uintptr_t imageBase, size_t imageSize,
                    Fault& fault) noexcept
{
    using ghsession::Reason;
    fault = {record.ExceptionCode, Reason::GuestException};
    if (record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record.NumberParameters < 2)
        return EXCEPTION_EXECUTE_HANDLER;

    // The instruction address can fall in a DLL or generated code. Only the
    // mapped main executable has a trusted range here. No address enters a report.
    const uintptr_t site = reinterpret_cast<uintptr_t>(record.ExceptionAddress);
    const bool inMain = imageBase && site >= imageBase && site - imageBase < imageSize;
    switch (record.ExceptionInformation[0]) {
    case 0:
        fault.reason = inMain ? Reason::MainImageAccessRead : Reason::AccessRead;
        if (!inMain) fault.readInstruction = record.ExceptionAddress;
        break;
    case 1: fault.reason = inMain ? Reason::MainImageAccessWrite : Reason::AccessWrite; break;
    case 8: fault.reason = inMain ? Reason::MainImageAccessExecute : Reason::AccessExecute; break;
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

// Use a C-style callback because an SEH boundary cannot own C++ unwind objects.
inline bool Call(int (*run)(void*), void* context, uintptr_t imageBase, size_t imageSize,
                 int& exitCode, Fault& fault)
{
    const bool previous = guarded;
    guarded = true;
    bool returned = false;
    __try {
        exitCode = run(context);
        returned = true;
    } __except (Capture(*GetExceptionInformation()->ExceptionRecord, imageBase, imageSize, fault)) {
        exitCode = static_cast<int>(fault.code);
    }
    guarded = previous;
    return returned;
}

} // namespace ghentry
