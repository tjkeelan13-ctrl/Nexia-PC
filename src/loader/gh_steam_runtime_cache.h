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
inline constexpr wchar_t kRepairDirectory[] = L"nexia_steam_7ae579f51378_repair\\";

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

enum class Failure { None, BridgeMissing, Storage, CacheContents, Download, Integrity, Memory, Worker, Cancelled };

inline Failure FetchFailure(ghrepo::FetchProblem reason)
{
    switch (reason) {
    case ghrepo::FetchProblem::Network: return Failure::Download;
    case ghrepo::FetchProblem::Integrity: return Failure::Integrity;
    case ghrepo::FetchProblem::Storage: return Failure::Storage;
    case ghrepo::FetchProblem::Memory: return Failure::Memory;
    }
    return Failure::Download;
}

inline const wchar_t* SetupMessage(Failure failure)
{
    switch (failure) {
    case Failure::BridgeMissing: return L"The Steam bridge is missing from this Nexia PC package. Install a fresh copy of the MSIX.";
    case Failure::Storage: return L"Nexia PC could not write the Steam runtime. Check free space on development storage, then retry.";
    case Failure::CacheContents: return L"Both Steam runtime folders contain unexpected items. Check the runtime folders on development storage.";
    case Failure::Download: return L"The download from Valve did not finish. Check the network connection and retry.";
    case Failure::Integrity: return L"The Steam runtime file failed verification. Retry to download a fresh copy.";
    case Failure::Memory: return L"There was too little memory to prepare Steam. Close other running apps and retry.";
    case Failure::Worker: return L"Nexia PC could not start Steam setup. Retry to start a new attempt.";
    default: return L"Steam runtime setup could not finish.";
    }
}

// CopyFile preserves the source's read-only bit. Restrict repair to ordinary
// files at known cache member names. Previous packages and unknown files stay intact.
inline bool AllowCacheWrite(const std::wstring& path, DWORD& original)
{
    original = GetFileAttributesW(path.c_str());
    if (original == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND;
    if (original & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    if (!(original & FILE_ATTRIBUTE_READONLY)) return true;
    const auto writable = original & ~FILE_ATTRIBUTE_READONLY;
    return SetFileAttributesW(path.c_str(), writable ? writable : FILE_ATTRIBUTE_NORMAL);
}

inline bool RemovePart(const std::wstring& path)
{
    DWORD original;
    return AllowCacheWrite(path, original) && (original == INVALID_FILE_ATTRIBUTES || DeleteFileW(path.c_str()));
}

// Only return a path to the caller after every final file matches. Atomic
// per-file replacement allows a retry to reuse the completed files.
template<class Fetch>
Failure Prepare(const std::wstring& dir, std::span<const Member> members,
                const std::vector<std::wstring>& previous, volatile LONG& cancel, Fetch fetch) {
    if (cancel) return Failure::Cancelled;
    if (!Directory(dir) && (!ghrepo::MakeDirs(dir) || !Directory(dir))) return Failure::Storage;
    if (!ExpectedFiles(dir, members)) return Failure::CacheContents;
    for (const auto& m : members) {
        if (cancel) return Failure::Cancelled;
        const auto name = ghrepo::Widen(m.name);
        const auto final = dir + name;
        if (Verified(final, m)) continue;
        const auto part = final + L".part";
        if (!RemovePart(part)) return Failure::Storage;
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
            if (!RemovePart(part)) return Failure::Storage;
        }
        if (!copied) {
            const auto fetched = cancel ? Failure::Cancelled : fetch(m, part);
            if (fetched != Failure::None || !Verified(part, m)) {
                RemovePart(part);
                if (cancel) return Failure::Cancelled;
                return fetched == Failure::None ? Failure::Integrity : fetched;
            }
        }
        DWORD partAttrs = INVALID_FILE_ATTRIBUTES, previousAttrs = INVALID_FILE_ATTRIBUTES;
        if (cancel || !AllowCacheWrite(part, partAttrs) || !AllowCacheWrite(final, previousAttrs) ||
            !MoveFileExW(part.c_str(), final.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            if (previousAttrs != INVALID_FILE_ATTRIBUTES && (previousAttrs & FILE_ATTRIBUTE_READONLY) &&
                !(previousAttrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
                SetFileAttributesW(final.c_str(), previousAttrs);
            RemovePart(part);
            return cancel ? Failure::Cancelled : Failure::Storage;
        }
    }
    return Failure::None;
}

// Do not load a directory containing unexpected files or remove user data to
// unblock setup. Salvage only the named, hash-verified members into a clean sibling.
template<class Fetch>
Failure PrepareRuntime(const std::wstring& root, std::span<const Member> members,
                       std::vector<std::wstring> previous, volatile LONG& cancel, Fetch fetch,
                       std::wstring& selected)
{
    selected.clear();
    if (cancel) return Failure::Cancelled;
    auto dir = root + kDirectory;
    const auto repair = root + kRepairDirectory;
    if (Directory(repair) && ExpectedFiles(repair, members)) {
        // A previous session may have repaired into the sibling. Keep using
        // its verified files even if the original directory disappeared.
        const auto complete = [&](const std::wstring& path) {
            return std::all_of(members.begin(), members.end(), [&](const Member& m) {
                return !cancel && Verified(path + ghrepo::Widen(m.name), m);
            });
        };
        if (Directory(dir) && ExpectedFiles(dir, members) && complete(dir)) {
            selected = dir;
            return Failure::None;
        }
        if (complete(repair)) {
            selected = repair;
            return Failure::None;
        }
        if (cancel) return Failure::Cancelled;
        previous.insert(previous.begin(), repair);
    }
    auto failure = Prepare(dir, members, previous, cancel, fetch);
    if (failure == Failure::CacheContents) {
        previous.insert(previous.begin(), dir);
        dir = repair;
        std::erase(previous, repair); // never try to repair a staging file from its own directory
        failure = Prepare(dir, members, previous, cancel, fetch);
    }
    if (failure == Failure::None) selected = std::move(dir);
    return failure;
}
} // namespace ghsteamrt
