// Win32 atomic file commits for 32-bit guests. The packaged x86 CRT implements
// rename() with MoveFileExA. Its paths must resolve exactly like CreateFile.
#pragma once
#include <windows.h>
#include <string>
#include "gh_x86_thunk.h"

namespace ghx86 {

template<std::wstring (*MapPath)(const wchar_t*)>
struct FileCommitBeds {
    static bool Resolve(const wchar_t* path, std::wstring& mapped)
    {
        if (!path || !*path) { SetLastError(ERROR_INVALID_NAME); return false; }
        mapped = MapPath(path);
        return true;
    }

    static bool Resolve(const char* path, std::wstring& mapped)
    {
        if (!path || !*path) { SetLastError(ERROR_INVALID_NAME); return false; }
        const int count = MultiByteToWideChar(CP_ACP, 0, path, -1, nullptr, 0);
        if (!count) return false;
        std::wstring wide(count, L'\0');
        if (!MultiByteToWideChar(CP_ACP, 0, path, -1, wide.data(), count)) return false;
        return Resolve(wide.c_str(), mapped);
    }

    template<typename Char, bool Extended>
    static uint64_t Move(Machine&, const uint32_t* args)
    {
        const auto from = reinterpret_cast<const Char*>(static_cast<uintptr_t>(args[0]));
        const auto to = reinterpret_cast<const Char*>(static_cast<uintptr_t>(args[1]));
        std::wstring source, destination;
        if (!Resolve(from, source)) return FALSE;
        if constexpr (Extended) {
            if (!to && !(args[2] & MOVEFILE_DELAY_UNTIL_REBOOT)) {
                SetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            if (to && !Resolve(to, destination)) return FALSE;
            return MoveFileExW(source.c_str(), to ? destination.c_str() : nullptr, args[2]);
        } else {
            if (!Resolve(to, destination)) return FALSE;
            return MoveFileW(source.c_str(), destination.c_str());
        }
    }

    template<typename Char>
    static uint64_t Replace(Machine&, const uint32_t* args)
    {
        const auto target = reinterpret_cast<const Char*>(static_cast<uintptr_t>(args[0]));
        const auto temp = reinterpret_cast<const Char*>(static_cast<uintptr_t>(args[1]));
        const auto backup = reinterpret_cast<const Char*>(static_cast<uintptr_t>(args[2]));
        std::wstring destination, replacement, recovery;
        if (!Resolve(target, destination) || !Resolve(temp, replacement) ||
            (backup && !Resolve(backup, recovery))) return FALSE;
        return ReplaceFileW(destination.c_str(), replacement.c_str(), backup ? recovery.c_str() : nullptr,
                            args[3], reinterpret_cast<void*>(static_cast<uintptr_t>(args[4])),
                            reinterpret_cast<void*>(static_cast<uintptr_t>(args[5])));
    }

    static void Register(ThunkRegistry& registry)
    {
        GH_X86_BED(registry, "kernel32.dll", "MoveFileA", 8, (Move<char, false>));
        GH_X86_BED(registry, "kernel32.dll", "MoveFileW", 8, (Move<wchar_t, false>));
        GH_X86_BED(registry, "kernel32.dll", "MoveFileExA", 12, (Move<char, true>));
        GH_X86_BED(registry, "kernel32.dll", "MoveFileExW", 12, (Move<wchar_t, true>));
        GH_X86_BED(registry, "kernel32.dll", "ReplaceFileA", 24, Replace<char>);
        GH_X86_BED(registry, "kernel32.dll", "ReplaceFileW", 24, Replace<wchar_t>);
    }
};

} // namespace ghx86
