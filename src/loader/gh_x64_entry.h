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

struct PreserveLastError {
    DWORD saved = GetLastError();
    ~PreserveLastError() { SetLastError(saved); }
};

// A crash observer must be able to abandon a sample without delivering another
// first-chance fault or consuming a stack guard. Protection can change after
// VirtualQuery, so only the result of a full OS copy can publish a word.
template<class Reader = decltype(&ReadProcessMemory)>
inline bool ReadDiagnosticWord(uintptr_t base, uintptr_t offset, uintptr_t& result,
                               Reader read = &ReadProcessMemory) noexcept
{
    PreserveLastError preserveError;
    if (!base || offset > UINTPTR_MAX - base) return false;
    const uintptr_t address = base + offset;
    const auto* source = reinterpret_cast<const void*>(address);
    MEMORY_BASIC_INFORMATION region{};
    if (VirtualQuery(source, &region, sizeof(region)) != sizeof(region) ||
        region.State != MEM_COMMIT || (region.Protect & PAGE_GUARD)) return false;
    switch (region.Protect & 0xff) {
    case PAGE_READONLY: case PAGE_READWRITE: case PAGE_WRITECOPY:
    case PAGE_EXECUTE_READ: case PAGE_EXECUTE_READWRITE: case PAGE_EXECUTE_WRITECOPY:
        break;
    default:
        return false;
    }
    const uintptr_t within = address - reinterpret_cast<uintptr_t>(region.BaseAddress);
    if (within >= region.RegionSize || region.RegionSize - within < sizeof(result)) return false;
    uintptr_t word{};
    SIZE_T copied = 0;
    if (!read(GetCurrentProcess(), source, &word, sizeof(word), &copied) ||
        copied != sizeof(word)) return false;
    result = word;
    return true;
}

// Sample only bytes on the current committed executable region. RPM fails
// without delivering a new access violation to an already dispatching thread.
inline size_t CopyCodeBytes(uintptr_t address, uint8_t* output, size_t wanted) noexcept
{
    PreserveLastError preserveError;
    MEMORY_BASIC_INFORMATION m{};
    if (!address || !wanted || VirtualQuery(reinterpret_cast<void*>(address), &m, sizeof(m)) != sizeof(m) ||
        m.State != MEM_COMMIT || (m.Protect & PAGE_GUARD)) return 0;
    const DWORD prot = m.Protect & 0xff;
    if (prot != PAGE_EXECUTE_READ && prot != PAGE_EXECUTE_READWRITE && prot != PAGE_EXECUTE_WRITECOPY)
        return 0;
    const size_t offset = address - reinterpret_cast<uintptr_t>(m.BaseAddress);
    if (offset >= m.RegionSize) return 0;
    const size_t available = m.RegionSize - offset;
    const size_t bytes = wanted < available ? wanted : available;
    SIZE_T copied = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), output, bytes, &copied)
        ? copied : 0;
}

// SecurityCookie is a VA after relocation. A directory can legitimately end
// before that optional field. Never look beyond the current mapped image.
inline uint64_t* ImageCookie(uint8_t* base, size_t size, const IMAGE_NT_HEADERS64& nt) noexcept
{
    if (nt.OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG) return nullptr;
    const auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG];
    constexpr size_t needed = offsetof(IMAGE_LOAD_CONFIG_DIRECTORY64, SecurityCookie) + sizeof(uint64_t);
    if (!dir.VirtualAddress || dir.Size < needed || dir.VirtualAddress > size ||
        needed > size - dir.VirtualAddress) return nullptr;
    const auto* config = reinterpret_cast<const IMAGE_LOAD_CONFIG_DIRECTORY64*>(base + dir.VirtualAddress);
    if (config->Size < needed || !config->SecurityCookie) return nullptr;
    const uint64_t va = config->SecurityCookie;
    const auto mapped = reinterpret_cast<uintptr_t>(base);
    if (va < mapped || va - mapped > size || sizeof(uint64_t) > size - (va - mapped)) return nullptr;
    return reinterpret_cast<uint64_t*>(va);
}

// Windows' unwind table proves which function contains the instruction. A
// leaf or funclet without a matching imported entry retains the general label.
inline const void* FunctionStart(const void* instruction) noexcept
{
    DWORD64 image = 0;
    const auto f = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(instruction), &image, nullptr);
    return f ? reinterpret_cast<const void*>(image + f->BeginAddress) : nullptr;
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
