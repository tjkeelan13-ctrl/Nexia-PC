// Adapt both Win32 directory search encodings to the launcher's mapped file API.
#pragma once

#include "gh_x86_win.h"

namespace ghx86 {
// Convert ANSI guest paths before calling the same VFS operations as their
// wide counterparts. Attribute data carries no pointers in either bitness.
inline std::wstring FilePathFromA(uint32_t address)
{
    const auto path = reinterpret_cast<const char*>(static_cast<uintptr_t>(address));
    const int count = path ? MultiByteToWideChar(CP_ACP, 0, path, -1, nullptr, 0) : 0;
    if (count <= 1) { SetLastError(ERROR_INVALID_NAME); return {}; }
    std::wstring wide(count, L'\0');
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, wide.data(), count)) return {};
    wide.resize(count - 1);
    return wide;
}

// The host process can be parked in a separate scratch directory. A CRT
// _getcwd or _fullpath must resolve against the same guest directory as the
// calls below, including when a graph is first created and later reopened.
inline BOOL SetGuestDirectory(const wchar_t* path)
{
    if (!path || !*path) { SetLastError(ERROR_INVALID_NAME); return FALSE; }
    // Bed_SetCurrentDirectoryW updates the virtual cwd even on failure.
    // Check the requested directory first so a failed _chdir leaves it intact.
    const DWORD need = Bed_GetFullPathNameW(path, 0, nullptr, nullptr);
    if (!need) return FALSE;
    std::wstring full(need, L'\0');
    const DWORD size = Bed_GetFullPathNameW(path, need, full.data(), nullptr);
    if (!size || size >= need) return FALSE;
    const DWORD attrs = Bed_GetFileAttributesW(full.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return FALSE;
    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) { SetLastError(ERROR_DIRECTORY); return FALSE; }
    return Bed_SetCurrentDirectoryW(full.c_str());
}

inline void RegisterGuestCurrentDirectory(ThunkRegistry& R)
{
    GH_X86_BED(R, "kernel32.dll", "GetCurrentDirectoryA", 8,
        [](Machine&, const uint32_t* a) -> uint64_t {
            return Bed_GetCurrentDirectoryA(a[0], (LPSTR)(uintptr_t)a[1]);
        });
    GH_X86_BED(R, "kernel32.dll", "GetCurrentDirectoryW", 8,
        [](Machine&, const uint32_t* a) -> uint64_t {
            return Bed_GetCurrentDirectoryW(a[0], (LPWSTR)(uintptr_t)a[1]);
        });
    GH_X86_BED(R, "kernel32.dll", "SetCurrentDirectoryA", 4,
        [](Machine&, const uint32_t* a) -> uint64_t {
            const auto path = FilePathFromA(a[0]);
            return !path.empty() && SetGuestDirectory(path.c_str());
        });
    GH_X86_BED(R, "kernel32.dll", "SetCurrentDirectoryW", 4,
        [](Machine&, const uint32_t* a) -> uint64_t {
            return SetGuestDirectory((LPCWSTR)(uintptr_t)a[0]);
        });
}

template<bool InstallCwd, auto PutPtrOut>
inline void RegisterDirectoryPathBeds(ThunkRegistry& R)
{
    if constexpr (InstallCwd) RegisterGuestCurrentDirectory(R);
    // lpFilePart points into the guest buffer, but the host writes eight
    // bytes to deliver it. Translate only after the buffer was filled.
    static_assert(thunk_bytes_of(&::GetFullPathNameW) == 16, "GetFullPathNameW");
    GH_X86_BED(R, "kernel32.dll", "GetFullPathNameW", 16,
        [](Machine&, const uint32_t* a) -> uint64_t {
            LPWSTR part = nullptr;
            const auto resolve = InstallCwd ? Bed_GetFullPathNameW : ::GetFullPathNameW;
            const DWORD n = resolve((LPCWSTR)(uintptr_t)a[0], a[1],
                                    (LPWSTR)(uintptr_t)a[2], a[3] ? &part : nullptr);
            if (a[3] && (!InstallCwd || (n && n < a[1])))
                PutPtrOut(a[3], (uintptr_t)part, "GetFullPathNameW");
            return n;
        });
    static_assert(thunk_bytes_of(&::GetFullPathNameA) == 16, "GetFullPathNameA");
    GH_X86_BED(R, "kernel32.dll", "GetFullPathNameA", 16,
        [](Machine&, const uint32_t* a) -> uint64_t {
            LPSTR part = nullptr;
            const auto resolve = InstallCwd ? Bed_GetFullPathNameA : ::GetFullPathNameA;
            const DWORD n = resolve((LPCSTR)(uintptr_t)a[0], a[1],
                                    (LPSTR)(uintptr_t)a[2], a[3] ? &part : nullptr);
            if (a[3] && (!InstallCwd || (n && n < a[1])))
                PutPtrOut(a[3], (uintptr_t)part, "GetFullPathNameA");
            return n;
        });
}

template<SECURITY_ATTRIBUTES* (*TranslateSA)(uint32_t)>
inline void RegisterFileSearchBeds(ThunkRegistry& R)
{
    GH_X86_BED(R, "kernel32.dll", "GetFileAttributesA", 4,
        [](Machine&, const uint32_t* a) -> uint64_t {
            const auto path = FilePathFromA(a[0]);
            return path.empty() ? INVALID_FILE_ATTRIBUTES : Bed_GetFileAttributesW(path.c_str());
        });
    GH_X86_BED(R, "kernel32.dll", "GetFileAttributesW", 4,
        [](Machine&, const uint32_t* a) -> uint64_t {
            return Bed_GetFileAttributesW((LPCWSTR)(uintptr_t)a[0]);
        });
    GH_X86_BED(R, "kernel32.dll", "GetFileAttributesExA", 12,
        [](Machine&, const uint32_t* a) -> uint64_t {
            const auto path = FilePathFromA(a[0]);
            return !path.empty() && Bed_GetFileAttributesExW(path.c_str(), (GET_FILEEX_INFO_LEVELS)a[1],
                                                             (void*)(uintptr_t)a[2]);
        });
    GH_X86_BED(R, "kernel32.dll", "GetFileAttributesExW", 12,
        [](Machine&, const uint32_t* a) -> uint64_t {
            return Bed_GetFileAttributesExW((LPCWSTR)(uintptr_t)a[0], (GET_FILEEX_INFO_LEVELS)a[1],
                                            (void*)(uintptr_t)a[2]);
        });
    GH_X86_BED(R, "kernel32.dll", "CreateDirectoryA", 8,
        [](Machine&, const uint32_t* a) -> uint64_t {
            const auto path = FilePathFromA(a[0]);
            return !path.empty() && Bed_CreateDirectoryW(path.c_str(), TranslateSA(a[1]));
        });
    GH_X86_BED(R, "kernel32.dll", "CreateDirectoryW", 8,
        [](Machine&, const uint32_t* a) -> uint64_t {
            return Bed_CreateDirectoryW((LPCWSTR)(uintptr_t)a[0], TranslateSA(a[1]));
        });

    // Beds rather than forwards because a find handle is NOT a kernel handle:
    // it is a pointer into the host's heap, above 4GB, and the M2 rule is that
    // anything returning a pointer has to be a bed. The loader's own detector
    // caught this one -- "returned a host pointer 0x1CA539831A0 above 4GB" --
    // which is the entire reason forwards check their return value.
    //
    // WIN32_FIND_DATA{A,W} needs no translation: every field is a DWORD, a
    // FILETIME or an inline character array, so the struct is byte-identical in
    // both bitnesses. Only the handle crosses.
    GH_X86_BED(R, "kernel32.dll", "FindFirstFileW", 8,
        [](Machine& m, const uint32_t* a) -> uint64_t {
            return m.host_handle_token(Bed_FindFirstFileW((LPCWSTR)(uintptr_t)a[0],
                                                          (LPWIN32_FIND_DATAW)(uintptr_t)a[1]));
        });
    GH_X86_BED(R, "kernel32.dll", "FindFirstFileExW", 24,
        [](Machine& m, const uint32_t* a) -> uint64_t {
            return m.host_handle_token(Bed_FindFirstFileExW((LPCWSTR)(uintptr_t)a[0],
                (FINDEX_INFO_LEVELS)a[1], (void*)(uintptr_t)a[2], (FINDEX_SEARCH_OPS)a[3],
                (void*)(uintptr_t)a[4], a[5]));
        });
    GH_X86_BED(R, "kernel32.dll", "FindFirstFileA", 8,
        [](Machine& m, const uint32_t* a) -> uint64_t {
            return m.host_handle_token(Bed_FindFirstFileA((LPCSTR)(uintptr_t)a[0],
                                                          (LPWIN32_FIND_DATAA)(uintptr_t)a[1]));
        });
    GH_X86_BED(R, "kernel32.dll", "FindFirstFileExA", 24,
        [](Machine& m, const uint32_t* a) -> uint64_t {
            return m.host_handle_token(Bed_FindFirstFileExA((LPCSTR)(uintptr_t)a[0],
                (FINDEX_INFO_LEVELS)a[1], (void*)(uintptr_t)a[2], (FINDEX_SEARCH_OPS)a[3],
                (void*)(uintptr_t)a[4], a[5]));
        });
    GH_X86_BED(R, "kernel32.dll", "FindNextFileW", 8,
        [](Machine& m, const uint32_t* a) -> uint64_t {
            return Bed_FindNextFileW(m.host_handle_of(a[0]),
                                     (LPWIN32_FIND_DATAW)(uintptr_t)a[1]) ? 1u : 0u;
        });
    GH_X86_BED(R, "kernel32.dll", "FindNextFileA", 8,
        [](Machine& m, const uint32_t* a) -> uint64_t {
            return Bed_FindNextFileA(m.host_handle_of(a[0]),
                                     (LPWIN32_FIND_DATAA)(uintptr_t)a[1]) ? 1u : 0u;
        });
    GH_X86_BED(R, "kernel32.dll", "FindClose", 4,
        [](Machine& m, const uint32_t* a) -> uint64_t {
            HANDLE h = m.host_handle_of(a[0]);
            if (h == INVALID_HANDLE_VALUE) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
            if (!Bed_FindClose(h)) return 0;
            m.host_handle_drop(a[0]);
            return 1;
        });
}
} // namespace ghx86
