// A managed install is playable only after its atomic completion marker is
// readable. Legacy installations predate the marker and still use the EXE scan.
#pragma once
#include <windows.h>
#include "cm_install_record.h"
#include <cstdint>
#include <string>
#include <string_view>

namespace ghdl {
enum class InstallState { Missing, Incomplete, Complete };

inline InstallState read_install_marker(const std::wstring& folder, uint32_t app) {
    std::wstring path = folder;
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/') path += L'\\';
    path += L"gh_install.txt";
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
            ? InstallState::Missing : InstallState::Incomplete;
    }
    char text[81];
    DWORD size = 0;
    const bool read = ReadFile(file, text, sizeof(text), &size, nullptr) != FALSE;
    CloseHandle(file);
    if (app && read && complete_install_record(std::string_view(text, size), app)) return InstallState::Complete;
    return InstallState::Incomplete;
}
}
