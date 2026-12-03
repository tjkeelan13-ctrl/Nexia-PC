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
} // namespace ghdl
