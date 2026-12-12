// Strict parsing shared by Play's install gate and Storage's directory scan.
// Storage can recognize completed orphaned installs before the library knows an app id.
#pragma once
#include <charconv>
#include <cstdint>
#include <string_view>

namespace ghdl {
inline bool complete_install_record(std::string_view record, uint32_t expectedApp = 0)
{
    constexpr std::string_view prefix = "app=", suffix = "\ncomplete=1\n";
    if (record.size() <= prefix.size() + suffix.size() || record.substr(0, prefix.size()) != prefix ||
        record.substr(record.size() - suffix.size()) != suffix) return false;
    const auto id = record.substr(prefix.size(), record.size() - prefix.size() - suffix.size());
    if (id.front() == '0') return false;
    uint32_t app = 0;
    const auto parsed = std::from_chars(id.data(), id.data() + id.size(), app);
    return parsed.ec == std::errc{} && parsed.ptr == id.data() + id.size() && (!expectedApp || app == expectedApp);
}
} // namespace ghdl
