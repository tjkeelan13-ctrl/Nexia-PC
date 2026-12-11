// Public media is available to the account library and to real, locally installed
// Steam titles. This policy does not authorize installs, user records or gameplay.
#pragma once
#include "gh_json.h"
#include <algorithm>
#include <cstdint>
#include <charconv>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace ghart {
struct LibraryAccess {
    std::unordered_set<uint32_t> owned, local;
    bool Fetch(uint32_t app) const { return app && (owned.contains(app) || local.contains(app)); }
};

// Store search and featured feeds use several CDN aliases. Rebuild the URL
// on one known origin from the product's own safe path. The timestamp query
// is optional and can be dropped. A plain header also works for older games.
inline std::string CatalogImageUrl(uint32_t app, std::string_view url)
{
    if (!app) return {};
    const std::string root = "steam/apps/" + std::to_string(app) + "/";
    const std::string base = "https://shared.steamstatic.com/store_item_assets/" + root;
    if (url.size() <= 512 && url.starts_with("https://")) {
        url.remove_prefix(8);
        const auto slash = url.find('/');
        const auto host = url.substr(0,slash);
        if (slash != url.npos && (host == "shared.steamstatic.com" || host == "shared.akamai.steamstatic.com" ||
            host == "shared.cloudflare.steamstatic.com" || host == "cdn.akamai.steamstatic.com" ||
            host == "cdn.cloudflare.steamstatic.com")) {
            auto path = url.substr(slash + 1);
            path = path.substr(0,path.find('?'));
            if (path.starts_with("store_item_assets/")) path.remove_prefix(sizeof("store_item_assets/")-1);
            if (path.starts_with(root)) {
                const auto file = path.substr(root.size());
                if (!file.empty() && file.front() != '/' && file.find("..") == file.npos &&
                    file.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz/_-.") == file.npos &&
                    (file.ends_with(".jpg") || file.ends_with(".png")))
                    return base + std::string(file);
            }
        }
    }
    return base + "header.jpg";
}

inline uint32_t SteamPublicAppId(std::string_view text)
{
    if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
    const auto begin = text.find_first_not_of(" \r\t\n");
    if (begin == text.npos) return 0;
    const char* first = text.data() + begin;
    const char* end = text.data() + text.find_last_not_of(" \r\t\n") + 1;
    uint32_t id = 0;
    auto parsed = std::from_chars(first,end,id);
    return parsed.ec == std::errc{} && parsed.ptr == end ? id : 0;
}

// Keep the most recently played local titles first, then the rest of the
// owned library. Each title contributes a cover and a banner to the disk pass.
inline std::vector<uint32_t> PrefetchOrder(const std::vector<uint32_t>& owned,
                                           const std::vector<uint32_t>& priority)
{
    std::unordered_set<uint32_t> seen;
    std::vector<uint32_t> result;
    for (const auto* ids : {&priority, &owned}) {
        for (uint32_t id : *ids) {
            if (id && seen.insert(id).second) result.push_back(id);
        }
    }
    return result;
}

// A malformed response or unavailable store does not establish absence. Only
// a successful record for the requested app may supply a path or a negative.
inline std::string StoreAssetPath(uint32_t app, std::string_view json, bool banner, bool& absent)
{
    absent = false;
    ghjson::Value root;
    std::string why;
    if (!ghjson::Parse(json.data(),json.size(),root,why)) return {};
    const auto* response = root.get("response");
    const auto* items = response ? response->get("store_items") : nullptr;
    if (!items || !items->isArr() || items->arr.empty()) return {};
    const auto& item = items->arr.front();
    const auto* id = item.get("appid");
    const auto* success = item.get("success");
    const auto* assets = item.get("assets");
    if (!id || !id->isInt || id->i != app || !success || !success->isInt || success->i != 1 ||
        !assets || !assets->isObj()) return {};
    const auto* fmt = assets->get("asset_url_format");
    const std::string prefix = "steam/apps/" + std::to_string(app) + "/${FILENAME}";
    if (!fmt || !fmt->isStr() || !fmt->s.starts_with(prefix)) return {};
    const auto suffix = std::string_view(fmt->s).substr(prefix.size());
    if (!suffix.empty() && (suffix.front() != '?' || suffix.find_first_not_of(
        "?=&0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-.") != suffix.npos)) return {};
    const auto* name = assets->get(banner ? "library_hero" : "library_capsule");
    if (banner && (!name || (name->isStr() && name->s.empty()))) name = assets->get("header");
    if (!name || (name->isStr() && name->s.empty())) { absent = true; return {}; }
    if (!name->isStr() || name->s.front() == '/' || name->s.find("..") != name->s.npos ||
        name->s.find_first_not_of("/0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-.") != name->s.npos)
        return {};
    return "steam/apps/" + std::to_string(app) + "/" + name->s + std::string(suffix);
}

inline bool MissingAsset(std::string_view error)
{
    return error.starts_with("HTTP 404 ") || error.starts_with("HTTP 410 ");
}
} // namespace ghart
