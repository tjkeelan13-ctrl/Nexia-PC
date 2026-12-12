// Console-local Workshop choices. Steam membership and downloaded payloads are separate.
#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <set>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ghws {
constexpr size_t MaxItems = 5000;
constexpr size_t MaxPictures = 9;
struct Policy {
    bool paused = false;
    std::set<uint64_t> disabled;
    std::optional<std::set<uint64_t>> only;
    bool Includes(uint64_t id) const { return only ? only->count(id) != 0 : disabled.count(id) == 0; }
    bool Mount(uint64_t id) const { return !paused && Includes(id); }
    void Toggle(uint64_t id) {
        auto& ids = only ? *only : disabled;
        if (!ids.erase(id)) ids.insert(id);
    }
};
inline bool Id(std::string_view s, uint64_t& value) {
    if (s.empty() || s.front()=='0') return false;
    const auto parsed = std::from_chars(s.data(), s.data() + s.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == s.data()+s.size() && value;
}
inline bool ParsePolicy(std::string_view s, Policy& out) {
    Policy parsed;
    if (!s.starts_with("nexia.workshop/1\n")) return false;
    s.remove_prefix(sizeof("nexia.workshop/1\n")-1);
    if (s.starts_with("paused\n")) { parsed.paused = true; s.remove_prefix(7); }
    else if (s.starts_with("active\n")) s.remove_prefix(7);
    else return false;
    while (!s.empty()) {
        auto e = s.find('\n');
        uint64_t id = 0;
        if (e == s.npos || !Id(s.substr(0,e), id) || !parsed.disabled.insert(id).second || parsed.disabled.size() > MaxItems) return false;
        s.remove_prefix(e+1);
    }
    out = std::move(parsed);
    return true;
}
inline std::string Serialize(const Policy& policy) {
    std::string bytes = policy.paused ? "nexia.workshop/1\npaused\n" : "nexia.workshop/1\nactive\n";
    for (auto id : policy.disabled) bytes += std::to_string(id) + '\n';
    return bytes;
}
inline std::string MountList(std::string_view state, const Policy& policy) {
    std::string result;
    while (!state.empty() && !policy.paused) {
        const auto n = state.find('\n');
        const auto row = state.substr(0,n);
        const auto tab = row.find('\t');
        uint64_t id = 0;
        if (tab != row.npos && Id(row.substr(0,tab), id) && policy.Mount(id)) { result += row; result += '\n'; }
        if (n == state.npos) break;
        state.remove_prefix(n+1);
    }
    return result;
}
// Metadata rows are intentionally not valid legacy inventory rows. The packaged
// bridge also applies the policy when a game asks about an item by ID directly.
inline std::string ActiveInventory(std::string_view state,const Policy& policy) {
    if (policy.paused) return "#paused\n";
    std::string out;
    if (policy.only) {
        out = "#only\n";
        for (auto id : *policy.only) out += "#allowed\t" + std::to_string(id) + '\n';
    } else for (auto id:policy.disabled) out+="#disabled\t"+std::to_string(id)+'\n';
    return out+MountList(state,policy);
}
// Account pagination is a snapshot. A failed or moving snapshot must never
// authorize a bulk unsubscribe or remove cached items during sync.
struct Snapshot {
    enum State { More, Complete, Invalid };
    State Page(uint32_t total, const std::vector<uint64_t>& rows) {
        if (!started) { expected=total; started=true; }
        if (total!=expected || expected>MaxItems) return Invalid;
        for (const auto id:rows) if (!id || !seen.insert(id).second) return Invalid;
        if (seen.size()>expected) return Invalid;
        if (seen.size()==expected) return Complete;
        return rows.empty()?Invalid:More;
    }
private:
    bool started=false;
    uint32_t expected=0;
    std::set<uint64_t> seen;
};
inline bool PrepareBatch(std::vector<uint64_t>& ids) {
    if (ids.empty() || ids.size()>MaxItems) return false;
    std::sort(ids.begin(),ids.end());
    if (!ids.front()) return false;
    ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
    return true;
}
inline bool PictureURL(std::string_view url) {
    if (!url.starts_with("https://") || url.size() > 1500) return false;
    url.remove_prefix(8);
    const auto p = url.find('/');
    if (p == url.npos || p + 1 == url.size()) return false;
    const auto host = url.substr(0,p);
    if (host != "images.steamusercontent.com" && host != "steamuserimages-a.akamaihd.net" &&
        host != "steamuserimages-a.akamai.steamstatic.com" && host != "shared.fastly.steamstatic.com" &&
        host != "shared.akamai.steamstatic.com") return false;
    return std::none_of(url.begin()+p, url.end(), [](unsigned char c){ return c < 33 || c > 126 || c == '\\' || c == '#'; });
}
inline void AddPicture(std::vector<std::string>& pictures, const std::string& url) {
    if (pictures.size() < MaxPictures && PictureURL(url) && std::find(pictures.begin(),pictures.end(),url)==pictures.end())
        pictures.push_back(url);
}
}
