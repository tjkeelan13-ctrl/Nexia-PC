// A match is only valid for the exact function start reported by Windows unwind
// metadata in the running launcher. A neighboring function is never a match.
#pragma once
#include <charconv>
#include <cstdint>
#include <string_view>

namespace ghentry {
struct LauncherSite { uint16_t id{}; std::string_view name{}; };

inline LauncherSite ExactLauncherSite(std::string_view table, uint32_t start) noexcept
{
    constexpr std::string_view header = "NexiaLauncherSites/1\n";
    if (!start || !table.starts_with(header)) return {};
    table.remove_prefix(header.size());
    while (!table.empty()) {
        const auto end = table.find('\n');
        if (end == table.npos || end < 12 || end > 115) return {};
        const auto row = table.substr(0, end);
        table.remove_prefix(end + 1);
        uint32_t rva{};
        const auto address = std::from_chars(row.data(),row.data()+8,rva,16);
        if (address.ec != std::errc{} || address.ptr != row.data()+8 || row[8] != ' ') return {};
        if (rva > start) return {};
        if (rva != start) continue;
        const auto sep = row.find(' ',9);
        if (sep == row.npos) return {};
        uint16_t id{};
        const auto parsed = std::from_chars(row.data()+9,row.data()+sep,id);
        const auto name = row.substr(sep+1);
        if (parsed.ec != std::errc{} || parsed.ptr != row.data()+sep || !id || name.empty() ||
            name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != name.npos) return {};
        return {id,name};
    }
    return {};
}
}
