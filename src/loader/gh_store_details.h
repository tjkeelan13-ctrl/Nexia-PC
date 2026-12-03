// Public Steam store metadata. Only bounded plain text and same-title, all-ages
// Steam CDN media can reach the game details screen.
#pragma once
#include "gh_json.h"
#include <algorithm>
#include <string_view>

namespace ghstore {
constexpr size_t MaxDocument = 256 * 1024;
struct Trailer { std::string name, url; };
struct Details {
    std::string description, developer, publisher, reviewLabel;
    uint32_t reviewCount = 0;
    int positive = -1;
    std::vector<Trailer> trailers;
};

inline const ghjson::Value* Get(const ghjson::Value* v, const char* key) { return v ? v->get(key) : nullptr; }
inline std::string_view String(const ghjson::Value* v) { return v && v->isStr() ? std::string_view(v->s) : std::string_view{}; }
inline int64_t Number(const ghjson::Value* v) { return v && v->isInt ? v->i : -1; }

// String values are drawn as DirectWrite text, never interpreted as markup.
inline std::string Plain(std::string_view in, size_t cap)
{
    std::string out;
    bool tag = false, space = false;
    for (size_t i = 0; i < in.size();) {
        unsigned char c = static_cast<unsigned char>(in[i++]);
        if (c == '<') { tag = true; space = true; continue; }
        if (tag) { if (c == '>') tag = false; continue; }
        if (c <= ' ' || c == 127) { space = true; continue; }
        std::string_view tail = in.substr(i - 1);
        if (c == '&') {
            if (tail.starts_with("&amp;")) { c = '&'; i += 4; }
            else if (tail.starts_with("&quot;")) { c = '"'; i += 5; }
            else if (tail.starts_with("&#39;")) { c = 39; i += 4; }
            else if (tail.starts_with("&nbsp;")) { i += 5; space = true; continue; }
        }
        size_t extra = c < 128 ? 0 : (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : 0;
        if (i + extra > in.size() || out.size() + 1 + extra + (space && !out.empty()) > cap) break;
        if (space && !out.empty()) out += ' ';
        space = false;
        out += static_cast<char>(c);
        out.append(in.substr(i, extra));
        i += extra;
    }
    return out;
}

inline std::string FirstName(const ghjson::Value* rows) {
    if (!rows || !rows->isArr() || rows->arr.empty()) return {};
    return Plain(String(rows->arr.front().get("name")), 120);
}

inline std::string TrailerUrl(uint32_t app, std::string_view path, std::string_view suffix)
{
    const std::string prefix = std::to_string(app) + "/";
    if (path.size() > 480 || !path.starts_with(prefix) || !path.ends_with(suffix) ||
        path.find("..") != path.npos || path.find("//") != path.npos) return {};
    for (char c : path) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '/' || c == '.' || c == '-' || c == '_') continue;
        return {};
    }
    return "https://video.akamai.steamstatic.com/store_trailers/" + std::string(path);
}

inline bool Parse(uint32_t app, std::string_view bytes, Details& out)
{
    if (!app || bytes.empty() || bytes.size() > MaxDocument) return false;
    ghjson::Value json; std::string err;
    if (!ghjson::Parse(bytes.data(), bytes.size(), json, err)) return false;
    auto items = Get(json.get("response"), "store_items");
    if (!items || !items->isArr() || items->arr.size() != 1) return false;
    const auto& item = items->arr.front();
    auto visible = item.get("visible");
    if (Number(item.get("appid")) != app || Number(item.get("success")) != 1 ||
        !visible || !visible->isBool() || !visible->b) return false;
    Details result;
    auto basic = item.get("basic_info");
    result.description = Plain(String(Get(basic, "short_description")), 2000);
    result.developer = FirstName(Get(basic, "developers"));
    result.publisher = FirstName(Get(basic, "publishers"));
    auto summary = Get(item.get("reviews"), "summary_filtered");
    const auto count = Number(Get(summary, "review_count"));
    const auto percent = Number(Get(summary, "percent_positive"));
    if (count > 0 && count <= UINT32_MAX && percent >= 0 && percent <= 100) {
        result.reviewCount = static_cast<uint32_t>(count);
        result.positive = static_cast<int>(percent);
        result.reviewLabel = Plain(String(Get(summary, "review_score_label")), 80);
    }
    for (const auto* group : {"highlights", "other_trailers"}) {
        auto movies = Get(item.get("trailers"), group);
        if (!movies || !movies->isArr()) continue;
        for (const auto& movie : movies->arr) {
            auto age = movie.get("all_ages");
            if (!age || !age->isBool() || !age->b) continue;
            auto streams = movie.get("adaptive_trailers");
            if (!streams || !streams->isArr()) continue;
            for (const auto& stream : streams->arr) {
                if (String(stream.get("encoding")) != "hls_h264") continue;
                auto url = TrailerUrl(app, String(stream.get("cdn_path")), ".m3u8");
                if (url.empty()) continue;
                if (std::none_of(result.trailers.begin(), result.trailers.end(), [&](const Trailer& t){ return t.url == url; })) {
                    auto label = Plain(String(movie.get("trailer_name")), 140);
                    result.trailers.push_back({label.empty() ? "Trailer" : label, std::move(url)});
                }
                break;
            }
            if (result.trailers.size() == 6) break;
        }
        if (result.trailers.size() == 6) break;
    }
    out = std::move(result);
    return true;
}

// Some older store records omit short_description in GetItems.
inline std::string BasicDescription(uint32_t app, std::string_view bytes)
{
    ghjson::Value root; std::string err;
    if (bytes.size() > MaxDocument || !ghjson::Parse(bytes.data(),bytes.size(),root,err)) return {};
    auto entry = root.get(std::to_string(app).c_str());
    auto ok = Get(entry, "success"), data = Get(entry, "data");
    if (!ok || !ok->isBool() || !ok->b || Number(Get(data, "steam_appid")) != app) return {};
    return Plain(String(Get(data, "short_description")), 2000);
}
} // namespace ghstore
