// Pinned inputs for the experimental MSIX's source-built Steam bridge.
#pragma once
#include "gh_repo.h"
#include <span>
#include <array>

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

// Last resort for a development volume containing unrelated files. Both
// locations are outside the add-on version tree traversed by CleanOrphans.
inline constexpr wchar_t kPrivateDirectory[] = L"nexia_steam_7ae579f51378_libs\\";
inline constexpr wchar_t kRecoveryDirectory[] = L"nexia_steam_7ae579f51378_recovery\\";
inline constexpr wchar_t kDataDirectory[] = L"nexia_steam_state\\";

inline bool TakePrefix(std::wstring_view& path, std::wstring_view prefix)
{
    if (path.size() < prefix.size() || _wcsnicmp(path.data(), prefix.data(), prefix.size())) return false;
    path.remove_prefix(prefix.size());
    return true;
}

inline bool TakeDirectory(std::wstring_view& path, std::wstring_view directory)
{
    const auto name = directory.substr(0, directory.size() - 1);
    auto tail = path;
    if (!TakePrefix(tail, name) || (!tail.empty() && tail.front() != L'\\')) return false;
    if (!tail.empty()) tail.remove_prefix(1);
    path = tail;
    return true;
}

// Only exact managed folders have this layout. Full signed packages may
// include other verified files and retain their own path handling.
inline bool ManagedSuffix(std::wstring_view& path, std::wstring_view devRoot, std::wstring_view localRoot)
{
    auto tail = path;
    if (TakePrefix(tail, devRoot) && (TakeDirectory(tail, kDirectory) || TakeDirectory(tail, kRepairDirectory))) {
        path = tail;
        return true;
    }
    tail = path;
    if (TakePrefix(tail, localRoot) && (TakeDirectory(tail, kPrivateDirectory) || TakeDirectory(tail, kRecoveryDirectory))) {
        path = tail;
        return true;
    }
    return false;
}

inline bool Relative(std::wstring_view path)
{
    return !path.empty() && path.front() != L'\\' && path.front() != L'/' && !(path.size() > 1 && path[1] == L':');
}

inline std::wstring AccountDataDirectory(std::wstring_view localRoot, std::wstring_view account)
{
    std::string key = account.empty() ? "anonymous" : ghrepo::Sha256Hex(account.data(), account.size() * sizeof(wchar_t));
    if (!account.empty() && key.size() != 64) return {};
    return std::wstring(localRoot) + kDataDirectory + ghrepo::Widen(key) + L"\\";
}

// Steam writes these trees alongside its binaries on a normal installation.
// The launcher binds the active managed code directory and private account
// root before guest entry. This VFS path lookup performs no filesystem I/O.
inline std::wstring WorkingDataPath(std::wstring_view path, std::wstring_view cwd,
                                    std::wstring_view active, std::wstring_view accountRoot)
{
    if (path.empty() || active.empty() || accountRoot.empty()) return {};
    std::wstring resolved;
    if (Relative(path)) {
        if (!TakeDirectory(cwd, active)) return {};
        resolved = cwd;
        if (!resolved.empty() && resolved.back() != L'\\') resolved += L'\\';
        resolved += path;
        path = resolved;
    } else if (!TakeDirectory(path, active)) return {};
    if (path.empty() || path.find_first_of(L":/") != path.npos) return {};
    std::vector<std::wstring_view> parts;
    while (!path.empty()) {
        const auto slash = path.find(L'\\');
        const auto part = path.substr(0, slash);
        if (part == L"..") {
            if (parts.empty()) return {};
            parts.pop_back();
        } else if (!part.empty() && part != L".") {
            if (part.back() == L'.' || part.back() == L' ') return {};
            parts.push_back(part);
        }
        if (slash == path.npos) break;
        path.remove_prefix(slash + 1);
    }
    if (parts.empty()) return {};
    const auto top = parts.front();
    for (const std::wstring_view name : {L"config", L"appcache", L"userdata", L"logs"}) {
        if (top.size() != name.size() || _wcsnicmp(top.data(), name.data(), top.size())) continue;
        std::wstring data(accountRoot);
        for (const auto part : parts) { data += part; data += L'\\'; }
        data.pop_back();
        return data;
    }
    return {};
}

inline DWORD DirectoryAttributes(const std::wstring& dir, DWORD* error = nullptr) {
    // Remove the separator so a file at a reserved folder name is identifiable.
    auto path = dir;
    if (path.size() > 3 && path.back() == L'\\') path.pop_back();
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (error) *error = attrs == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
    return attrs;
}

inline bool Directory(const std::wstring& dir) {
    const auto attr = DirectoryAttributes(dir);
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
enum class Contents { Absent, Clean, Unexpected, Inaccessible };

// Each nonterminal Find call can fail independently. Classify an I/O error
// separately from a successfully observed unrelated file.
inline Contents Inspect(const std::wstring& dir, std::span<const Member> members) {
    DWORD error;
    const auto attr = DirectoryAttributes(dir, &error);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Contents::Absent : Contents::Inaccessible;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return Contents::Unexpected;
    WIN32_FIND_DATAW fd{};
    HANDLE scan = FindFirstFileExW((dir + L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    if (scan == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_NO_MORE_FILES ? Contents::Clean : Contents::Inaccessible;
    }
    Contents result = Contents::Clean;
    for (;;) {
        if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) {
            const bool allowed = !(fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
                std::any_of(members.begin(), members.end(), [&](const Member& m) {
                    const auto name = ghrepo::Widen(m.name);
                    return !_wcsicmp(fd.cFileName, name.c_str()) || !_wcsicmp(fd.cFileName, (name + L".part").c_str());
                });
            if (!allowed) { result = Contents::Unexpected; break; }
        }
        if (!FindNextFileW(scan, &fd)) {
            if (GetLastError() != ERROR_NO_MORE_FILES) result = Contents::Inaccessible;
            break;
        }
    }
    FindClose(scan);
    return result;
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
    case Failure::Storage: return L"Nexia PC could not write the Steam runtime. Check available storage and access, then retry.";
    case Failure::CacheContents: return L"Each Steam runtime location contains unexpected items. Nexia PC preserved those files.";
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
    const auto contents = Inspect(dir, members);
    if (contents != Contents::Clean) return contents == Contents::Unexpected ? Failure::CacheContents : Failure::Storage;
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

// Shared by the read-only travel check and Play. Recheck directory contents
// after hashing so concurrent additions cannot silently enter a DLL search path.
template<class Cancel>
bool VerifiedSlot(const std::wstring& dir, Contents contents, std::span<const Member> members, Cancel cancelled)
{
    return contents == Contents::Clean && !cancelled() &&
        std::all_of(members.begin(), members.end(), [&](const Member& m) {
            return !cancelled() && Verified(dir + ghrepo::Widen(m.name), m);
        }) && Inspect(dir, members) == Contents::Clean;
}

// A dirty directory may donate one of the three known members, never a
// search path. Prefer an already-complete installation across process starts.
// One additional fixed private slot can recover when all previous caches contain unrelated files.
template<class Fetch>
Failure PrepareRuntime(const std::wstring& root, const std::wstring& localRoot, std::span<const Member> members,
                       std::vector<std::wstring> previous, volatile LONG& cancel, Fetch fetch,
                       std::wstring& selected)
{
    selected.clear();
    const std::array<std::wstring, 4> slots{root + kDirectory, root + kRepairDirectory,
        localRoot + kPrivateDirectory, localRoot + kRecoveryDirectory};
    std::array<Contents, 4> contents;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (cancel) return Failure::Cancelled;
        contents[i] = Inspect(slots[i], members);
        if (VerifiedSlot(slots[i], contents[i], members, [&] { return cancel != 0; })) {
            selected = slots[i];
            return Failure::None;
        }
    }
    auto failure = Failure::CacheContents;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (cancel) return Failure::Cancelled;
        if (contents[i] == Contents::Inaccessible) { failure = Failure::Storage; continue; }
        if (contents[i] == Contents::Unexpected) continue;
        auto sources = previous;
        for (size_t j = slots.size(); j-- > 0;)
            if (j != i && Directory(slots[j])) sources.insert(sources.begin(), slots[j]);
        auto result = Prepare(slots[i], members, sources, cancel, fetch);
        if (result == Failure::None) {
            const auto ready = Inspect(slots[i], members);
            if (ready == Contents::Clean) { selected = slots[i]; return Failure::None; }
            result = ready == Contents::Unexpected ? Failure::CacheContents : Failure::Storage;
        }
        if (result == Failure::Storage) failure = result;
        else if (result != Failure::CacheContents) return result;
    }
    return failure;
}
} // namespace ghsteamrt
