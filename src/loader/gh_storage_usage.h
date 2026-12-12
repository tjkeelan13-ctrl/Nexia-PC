// File sizes in Nexia-managed locations. Symlinks and Windows junctions are
// never followed. Category totals are disjoint, including incomplete installs.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ghstorage {
namespace fs = std::filesystem;
enum class Area { Games, Workshop, Saves, Incomplete, Cache, ShaderCache, Backups, Count };
enum class RootKind { Games, Custom, Saves, Cache, ShaderCache, Backups, LoosePageCache };
struct Root { fs::path path; RootKind kind; };
struct Usage {
    std::array<uint64_t, static_cast<size_t>(Area::Count)> bytes{};
    size_t visited = 0, skipped = 0;
    bool limited = false;
};

inline std::wstring Lower(std::wstring name)
{
    for (auto& c : name) if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
    return name;
}

// Only app-page JSON records are included from the top of LocalState. Never
// walk other folders or open, parse, or report filenames from private state.
inline bool LoosePage(const std::wstring& name)
{
    const std::wstring prefix = L"nexia_store_";
    if (!name.starts_with(prefix) || !name.ends_with(L".json")) return false;
    auto id = name.substr(prefix.size(), name.size() - prefix.size() - 5);
    if (id.starts_with(L"app_")) id.erase(0, 4);
    else if (id.ends_with(L"_basic")) id.resize(id.size() - 6);
    return !id.empty() && id.size() <= 10 && id.find_first_not_of(L"0123456789") == id.npos;
}

inline bool Link(const fs::path& path, fs::file_status st, std::error_code& ec)
{
#ifdef _WIN32
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
        return true;
    }
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT) return true;
#else
    (void)path;
    (void)ec;
#endif
    return fs::is_symlink(st);
}

template<class Partial>
Usage Measure(const std::vector<Root>& roots, Partial partialInstall, const std::atomic<bool>& cancel,
              size_t maxEntries = 350000, unsigned maxDepth = 64)
{
    Usage usage;
    for (const Root& root : roots) {
        if (cancel.load() || usage.limited) break;
        std::error_code ec;
        const auto status = fs::symlink_status(root.path, ec);
        if (status.type() == fs::file_type::not_found) continue;
        if (ec || !fs::is_directory(status) || Link(root.path, status, ec)) { ++usage.skipped; continue; }
        const Area base = root.kind == RootKind::Saves ? Area::Saves
                        : root.kind == RootKind::Cache || root.kind == RootKind::LoosePageCache ? Area::Cache
                        : root.kind == RootKind::Backups ? Area::Backups
                        : root.kind == RootKind::ShaderCache ? Area::ShaderCache : Area::Games;
        struct Dir { fs::directory_iterator it; Area area; };
        std::vector<Dir> stack;
        stack.push_back({fs::directory_iterator(root.path, ec), base});
        if (ec) { ++usage.skipped; continue; }
        while (!stack.empty() && !cancel.load()) {
            auto& dir = stack.back();
            if (dir.it == fs::directory_iterator{}) { stack.pop_back(); continue; }
            if (usage.visited >= maxEntries) { usage.limited = true; break; }
            ++usage.visited;
            const fs::directory_entry entry = *dir.it;
            Area area = dir.area;
            dir.it.increment(ec);
            if (ec) { ++usage.skipped; ec.clear(); }
            const std::wstring name = Lower(entry.path().filename().wstring());
            if (root.kind == RootKind::LoosePageCache && !LoosePage(name)) continue;
            const auto st = entry.symlink_status(ec);
            if (ec || Link(entry.path(), st, ec)) { ++usage.skipped; continue; }
            if (fs::is_regular_file(st)) {
                const auto bytes = entry.file_size(ec);
                if (ec) ++usage.skipped;
                else usage.bytes[static_cast<size_t>(area)] += bytes;
                continue;
            }
            if (!fs::is_directory(st) || root.kind == RootKind::LoosePageCache) continue;
            const size_t depth = stack.size();
            if (depth > maxDepth) { ++usage.skipped; continue; }
            if (area == Area::Games) {
                if (depth == 1 && root.kind == RootKind::Games && name == L"workshop") area = Area::Workshop;
                else if (depth == 1 && root.kind == RootKind::Custom && name == L".staging") area = Area::Incomplete;
                else if (depth == 1 && root.kind == RootKind::Games && partialInstall(entry.path())) area = Area::Incomplete;
                else if (depth > 1 && (name == L"save" || name == L"saves" || name == L"savegames")) area = Area::Saves;
            }
            fs::directory_iterator children(entry, ec);
            if (ec) ++usage.skipped;
            else stack.push_back({std::move(children), area});
        }
    }
    return usage;
}

enum class Travel { Install, Finish, Executable, Blocked, SignIn, Runtime, OnlineSteam, OptionalSteam, Local };
inline Travel OfflineStatus(bool installed, bool incomplete, bool executable, bool blocked, bool steam,
                            bool needsQr, bool required, bool verified)
{
    if (incomplete) return Travel::Finish;
    if (!installed) return Travel::Install;
    if (!executable) return Travel::Executable;
    if (blocked) return Travel::Blocked;
    if (steam && needsQr) return Travel::SignIn;
    if (required) return verified ? Travel::OnlineSteam : Travel::Runtime;
    return steam ? Travel::OptionalSteam : Travel::Local;
}
} // namespace ghstorage
