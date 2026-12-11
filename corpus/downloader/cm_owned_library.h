#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>

namespace ghdl {

// Kept separate from gh_owned.txt: older in-game runtimes can rewrite that file
// with an unscoped list. Only reuse a cached library when its owner matches.
inline std::string owned_library_header(uint64_t accountId)
{
    return "nexia.owned-library/1\t" + std::to_string(accountId) + "\n";
}

inline std::string_view cached_library_rows(uint64_t accountId, std::string_view cache)
{
    if (!accountId) return {};
    const auto header = owned_library_header(accountId);
    if (!cache.starts_with(header)) return {};
    return cache.substr(header.size());
}
// A full drive can leave the older, atomic snapshot in place. It is still
// safe for offline browsing only if this account still owns every cached ID.
inline bool can_keep_library_snapshot(uint64_t accountId, std::string_view snapshot,
                                      const std::unordered_set<uint32_t>& current)
{
    const auto header = owned_library_header(accountId);
    if (!accountId || !snapshot.starts_with(header)) return false;
    snapshot.remove_prefix(header.size());
    while (!snapshot.empty()) {
        const auto end = snapshot.find('\n');
        if (end == snapshot.npos) return false;
        const auto line = snapshot.substr(0, end);
        const auto tab = line.find('\t');
        if (tab == line.npos) return false;
        uint32_t app = 0;
        const char* last = line.data() + tab;
        const auto parsed = std::from_chars(line.data(), last, app);
        if (parsed.ec != std::errc{} || parsed.ptr != last || !app || !current.contains(app)) return false;
        snapshot.remove_prefix(end + 1);
    }
    return true;
}
// The add-on background callback also uses -3 for an account changed during
// an in-flight request. Never overlap that with a transient CM reply failure.
inline int library_refresh_result(int queryResult)
{
    return queryResult == 0 || queryResult == -2 ? queryResult : -1;
}
} // namespace ghdl
