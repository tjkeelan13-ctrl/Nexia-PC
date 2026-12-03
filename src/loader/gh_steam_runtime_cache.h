// Pinned inputs for the experimental MSIX's source-built Steam bridge.
#pragma once
#include "gh_repo.h"
#include <span>

namespace ghsteamrt {
struct Member {
    const char* name;
    uint32_t offset, compressed, size;
    const char* sha256;
};
inline constexpr char kUrl[] = "https://client-update.steamstatic.com/steamcmd_bins_win32.zip.7ae579f513787b332395a86b4515b400c2f57eaa";
inline constexpr Member kLibraries[] = {
    {"steamclient64.dll", 9095322, 9830608, 25546904, "71b391fe9f3e2006cbc81a5c75eef3eb4186012deabfdb2c8b7e8d4850ecf640"},
    {"tier0_s64.dll", 22789230, 217477, 429720, "af89cb6e94b20a5660d8f33427460fcd3b5e43e16b13372321d09cebab1288b8"},
    {"vstdlib_s64.dll", 23213151, 241593, 486040, "9bb287b195f0a246f68ea462371178d9a2ebc23b03df295606ef189910aee2d2"},
};
// Content revision, independent of launcher/package version and account.
inline constexpr wchar_t kDirectory[] = L"nexia_steam_7ae579f51378\\";

inline bool Directory(const std::wstring& dir) {
    const auto attr = GetFileAttributesW(dir.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

inline bool Verified(const std::wstring& path, const Member& m) {
    WIN32_FILE_ATTRIBUTE_DATA f{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &f) ||
        (f.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        f.nFileSizeHigh || f.nFileSizeLow != m.size) return false;
    std::vector<uint8_t> bytes;
    return ghrepo::ReadFileAll(path, bytes, m.size) && bytes.size() == m.size &&
           ghrepo::Sha256Hex(bytes.data(), bytes.size()) == m.sha256;
}

inline ghrepo::FileEntry Source(const Member& m) {
    ghrepo::FileEntry f;
    f.path = m.name;
    f.size = m.size;
    f.sha256 = m.sha256;
    f.hasFrom = true;
    f.from = {kUrl, "deflate", m.sha256, m.offset, m.compressed, {}};
    return f;
}

// Installed package records live in app-local data. After a reinstall, old
// versioned package directories can still supply the three known library files.
// No code or paths in these directories are trusted as provider metadata.
inline std::vector<std::wstring> PreviousInstalls(const std::wstring& addonRoot) {
    const std::wstring root = addonRoot + L"steam-runtime\\";
    if (!Directory(addonRoot) || !Directory(root)) return {};
    std::vector<std::pair<uint64_t, std::wstring>> versions;
    WIN32_FIND_DATAW fd{};
    HANDLE scan = FindFirstFileW((root + L"*").c_str(), &fd);
    if (scan == INVALID_HANDLE_VALUE) return {};
    unsigned examined = 0;
    do {
        uint64_t version = 0;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            ghrepo::ParseVersion(ghrepo::Narrow(fd.cFileName), &version))
            versions.emplace_back(version, root + fd.cFileName + L"\\");
    } while (++examined < 128 && FindNextFileW(scan, &fd));
    FindClose(scan);
    std::sort(versions.rbegin(), versions.rend());
    std::vector<std::wstring> result;
    for (const auto& entry : versions) result.push_back(entry.second);
    return result;
}

// This directory is a DLL search location. Do not hand the loader a cache
// containing unrecognised files or redirected entries.
inline bool ExpectedFiles(const std::wstring& dir, std::span<const Member> members) {
    WIN32_FIND_DATAW fd{};
    HANDLE scan = FindFirstFileW((dir + L"*").c_str(), &fd);
    if (scan == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool ok = true;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        ok = !(fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
             std::any_of(members.begin(), members.end(), [&](const Member& m) {
                 const auto name = ghrepo::Widen(m.name);
                 return !_wcsicmp(fd.cFileName, name.c_str()) || !_wcsicmp(fd.cFileName, (name + L".part").c_str());
             });
    } while (ok && FindNextFileW(scan, &fd));
    ok = ok && GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(scan);
    return ok;
}

enum class Failure { None, Storage, Download, Cancelled };

// Only return a path to the caller after every final file matches. Atomic
// per-file replacement allows a retry to reuse the completed files.
template<class Fetch>
Failure Prepare(const std::wstring& dir, std::span<const Member> members,
                const std::vector<std::wstring>& previous, volatile LONG& cancel, Fetch fetch) {
    if (!ghrepo::MakeDirs(dir) || !Directory(dir) || !ExpectedFiles(dir, members)) return Failure::Storage;
    for (const auto& m : members) {
        if (cancel) return Failure::Cancelled;
        const auto name = ghrepo::Widen(m.name);
        const auto final = dir + name;
        if (Verified(final, m)) continue;
        const auto part = final + L".part";
        if (!DeleteFileW(part.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) return Failure::Storage;
        bool copied = false;
        for (const auto& old : previous) {
            // Copy to staging first: only the verified copy will be published.
            WIN32_FILE_ATTRIBUTE_DATA attrs{};
            const auto source = old + name;
            if (!GetFileAttributesExW(source.c_str(), GetFileExInfoStandard, &attrs) ||
                attrs.nFileSizeHigh || attrs.nFileSizeLow != m.size ||
                (attrs.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) continue;
            if (CopyFileW(source.c_str(), part.c_str(), TRUE) && Verified(part, m)) {
                copied = true;
                break;
            }
            if (!DeleteFileW(part.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) return Failure::Storage;
        }
        if (!copied && (cancel || !fetch(m, part) || !Verified(part, m))) {
            DeleteFileW(part.c_str());
            return cancel ? Failure::Cancelled : Failure::Download;
        }
        if (cancel || !MoveFileExW(part.c_str(), final.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(part.c_str());
            return cancel ? Failure::Cancelled : Failure::Storage;
        }
    }
    return Failure::None;
}
} // namespace ghsteamrt
