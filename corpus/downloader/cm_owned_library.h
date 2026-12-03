#pragma once

#include <cstdint>
#include <string>
#include <string_view>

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
// The add-on background callback also uses -3 for an account changed during
// an in-flight request. Never overlap that with a transient CM reply failure.
inline int library_refresh_result(int queryResult)
{
    return queryResult == 0 || queryResult == -2 ? queryResult : -1;
}
} // namespace ghdl
