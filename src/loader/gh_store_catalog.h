// Anonymous Steam Store discovery. A catalog row is a public listing, never a license.
#pragma once
#include "gh_store_details.h"
#include <array>
#include <cstdint>
#include <vector>

namespace ghcatalog {
enum class Feed { NewReleases, TopSellers, Deals, Search };
struct Item {
    uint32_t app{};
    std::string name, price, image;
    int discount{};
};
struct Page {
    Feed feed{};
    std::string query;
    std::vector<Item> items;
    bool loading{}, failed{}, cached{};
};
using Browse = std::array<std::vector<Item>,3>;
constexpr std::array<const char*,3> BrowseKeys{"new_releases","top_sellers","specials"};
constexpr size_t MaxDocument = 256 * 1024, MaxItems = 40, MaxQueryBytes = 192;

inline std::string SearchTerm(std::string_view input)
{
    // Do not change punctuation in a title. Escaping belongs to the HTTP boundary.
    const auto start = input.find_first_not_of(" \t\r\n");
    if (start == input.npos) return {};
    const auto term = input.substr(start, input.find_last_not_of(" \t\r\n") - start + 1);
    if (term.size() > MaxQueryBytes ||
        std::any_of(term.begin(), term.end(), [](unsigned char c){ return c < 32 || c == 127; })) return {};
    return std::string(term);
}

inline std::string DisplayPrice(std::string_view currency, int64_t cents)
{
    // These two public endpoints report hundredths, including JPY. Currency
    // codes disambiguate regional prices. Zero alone can also mean unpriced.
    if (cents <= 0 || cents > 100000000000LL || currency.size() != 3 ||
        !std::all_of(currency.begin(),currency.end(),[](char c){ return c >= 'A' && c <= 'Z'; })) return {};
    std::string value = std::string(currency) + " " + std::to_string(cents / 100);
    if (cents % 100) {
        value += '.';
        if (cents % 100 < 10) value += '0';
        value += std::to_string(cents % 100);
    }
    return value;
}

inline bool ReadRows(const ghjson::Value* rows, bool search, std::vector<Item>& result)
{
    if (!rows || !rows->isArr()) return false;
    std::vector<Item> parsed;
    for (const auto& row : rows->arr) {
        const auto id = ghstore::Number(row.get("id"));
        const auto* type = row.get("type");
        if (id <= 0 || id > UINT32_MAX ||
            (search ? ghstore::String(type) != "app" : ghstore::Number(type) != 0)) continue;
        const auto* windows = search ? ghstore::Get(row.get("platforms"),"windows") : row.get("windows_available");
        const auto* video = row.get(search ? "streamingvideo" : "streamingvideo_available");
        if ((windows && windows->isBool() && !windows->b) || (video && video->isBool() && video->b)) continue;
        if (std::any_of(parsed.begin(),parsed.end(),[&](const Item& i){ return i.app == id; })) continue;
        Item item;
        item.app = static_cast<uint32_t>(id);
        item.name = ghstore::Plain(ghstore::String(row.get("name")),180);
        if (item.name.empty()) continue;
        const auto* price = search ? row.get("price") : &row;
        const int64_t final = ghstore::Number(ghstore::Get(price,search ? "final" : "final_price"));
        item.price = DisplayPrice(ghstore::String(ghstore::Get(price,"currency")),final);
        const int64_t discount = ghstore::Number(row.get("discount_percent"));
        if (discount > 0 && discount <= 100) item.discount = static_cast<int>(discount);
        const auto* free = row.get("is_free");
        if (free && free->isBool() && free->b) item.price = "Free";
        for (auto key : {"header_image","large_capsule_image","small_capsule_image","tiny_image"}) {
            auto image = ghstore::String(row.get(key));
            if (image.empty() || image.size() > 512) continue;
            item.image.assign(image);
            break; // ghart validates host and application before starting any image request.
        }
        parsed.push_back(std::move(item));
        if (parsed.size() == MaxItems) break;
    }
    result = std::move(parsed);
    return true;
}

inline bool ParseBrowse(const std::string& document, Browse& result)
{
    ghjson::Value root;
    std::string error;
    if (document.size() > MaxDocument || !ghjson::Parse(document.data(),document.size(),root,error) ||
        ghstore::Number(root.get("status")) != 1) return false;
    Browse parsed;
    for (size_t i = 0; i < BrowseKeys.size(); ++i)
        if (!ReadRows(ghstore::Get(root.get(BrowseKeys[i]),"items"),false,parsed[i])) return false;
    result = std::move(parsed);
    return true;
}
inline bool ParseSearch(const std::string& document, std::vector<Item>& result)
{
    ghjson::Value root;
    std::string error;
    return document.size() <= MaxDocument && ghjson::Parse(document.data(),document.size(),root,error) &&
        ghstore::Number(root.get("total")) >= 0 && ReadRows(root.get("items"),true,result);
}

inline bool Includes(const Page& page, uint32_t app)
{
    return app && std::any_of(page.items.begin(),page.items.end(),[app](const Item& i){ return app == i.app; });
}
} // namespace ghcatalog
