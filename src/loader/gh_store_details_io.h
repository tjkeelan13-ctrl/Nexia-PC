// Disk reads have their own worker so a visible game's saved details never
// wait for an earlier title's HTTP response. Public store HTTP is single-flight.
#pragma once
#include "gh_store_details.h"
#include <utility>

namespace ghstore {
struct Page {
    Details details;
    bool available = false, saved = false;
};
struct Reader {
    std::mutex mutex;
    uint32_t wanted = 0, disk = 0, priority = 0;
    bool reading = false, fetching = false;
    ULONGLONG requested = 0, retryPrefetch = 0;
    std::vector<uint32_t> library;
    size_t next = 0;
    std::shared_ptr<const Page> page;
};
inline Reader& State() { static auto* state = new Reader; return *state; }

inline bool Readable(uint32_t app)
{
    std::lock_guard lock(ghart::g_art.mu);
    return app && ghart::Readable(app);
}
inline bool CanFetch(uint32_t app)
{
    std::lock_guard lock(ghart::g_art.mu);
    return app && ghart::Allowed(app);
}

constexpr size_t MaxCacheBytes = 24 * 1024;
inline std::wstring CachePath(uint32_t app)
{
    return std::wstring(kLocalState) + L"nexia_store_app_" + std::to_wstring(app) + L".json";
}
inline std::string ReadDocument(const std::wstring& path, size_t limit)
{
    std::vector<uint8_t> b;
    if (!ghrepo::ReadFileAll(path, b, limit)) return {};
    return {b.begin(), b.end()};
}
inline std::string FetchDocument(const std::string& url)
{
    std::vector<uint8_t> b;
    std::string why;
    if (!ghrepo::HttpGet(url, MaxDocument, &b, nullptr, nullptr, nullptr, why)) return {};
    return {b.begin(), b.end()};
}

inline bool Useful(const Details& d)
{
    return !d.description.empty() || !d.developer.empty() || !d.publisher.empty() ||
           d.positive >= 0 || !d.trailers.empty();
}
inline void FillMissing(Details& d, const Details& previous)
{
    if (d.description.empty()) d.description = previous.description;
    if (d.developer.empty()) d.developer = previous.developer;
    if (d.publisher.empty()) d.publisher = previous.publisher;
    if (d.positive < 0) {
        d.positive = previous.positive;
        d.reviewCount = previous.reviewCount;
        d.reviewLabel = previous.reviewLabel;
    }
    if (d.trailers.empty()) d.trailers = previous.trailers;
}

// Only fields consumed by the UI enter the per-app cache. Never store the
// original server document, HTTP headers, account identifiers or session data.
inline std::string Encode(uint32_t app, const Details& d)
{
    auto quoted = [](const std::string& s) { return "\"" + ghrepo::JsonEsc(s) + "\""; };
    std::string doc = "{\"version\":1,\"app\":" + std::to_string(app) +
        ",\"description\":" + quoted(d.description) + ",\"developer\":" + quoted(d.developer) +
        ",\"publisher\":" + quoted(d.publisher) + ",\"count\":" + std::to_string(d.reviewCount) +
        ",\"positive\":" + std::to_string(d.positive) + ",\"label\":" + quoted(d.reviewLabel) +
        ",\"trailers\":[";
    for (size_t i = 0; i < d.trailers.size(); ++i) {
        if (i) doc += ',';
        doc += "{\"name\":" + quoted(d.trailers[i].name) + ",\"url\":" + quoted(d.trailers[i].url) + "}";
    }
    return doc + "]}";
}

inline bool Decode(uint32_t app, const std::string& doc, Details& out)
{
    ghjson::Value root;
    std::string err;
    if (!app || doc.empty() || doc.size() > MaxCacheBytes ||
        !ghjson::Parse(doc.data(), doc.size(), root, err) ||
        Number(root.get("version")) != 1 || Number(root.get("app")) != app) return false;
    auto field = [](const ghjson::Value& obj, const char* key, size_t cap) {
        auto s = String(obj.get(key));
        if (s.size() > cap || std::any_of(s.begin(), s.end(), [](unsigned char c){ return c < 32 || c == 127; })) return std::string{};
        return std::string(s);
    };
    Details d;
    d.description = field(root, "description", 2000);
    d.developer = field(root, "developer", 120);
    d.publisher = field(root, "publisher", 120);
    const auto count = Number(root.get("count")), percent = Number(root.get("positive"));
    if (count > 0 && count <= UINT32_MAX && percent >= 0 && percent <= 100) {
        d.positive = static_cast<int>(percent);
        d.reviewCount = static_cast<uint32_t>(count);
        d.reviewLabel = field(root, "label", 80);
    }
    const auto* movies = root.get("trailers");
    constexpr std::string_view prefix = "https://video.akamai.steamstatic.com/store_trailers/";
    if (movies && movies->isArr() && movies->arr.size() <= 6) for (const auto& entry : movies->arr) {
        auto url = String(entry.get("url"));
        if (!url.starts_with(prefix)) continue;
        auto checked = TrailerUrl(app, url.substr(prefix.size()), ".m3u8");
        if (!checked.empty()) d.trailers.push_back({field(entry, "name", 140), std::move(checked)});
    }
    if (!Useful(d)) return false;
    out = std::move(d);
    return true;
}
// The Win32 reader only shares read access. Keep our read handles closed
// during atomic replacement, including when prefetch and the disk worker meet.
inline std::mutex& CacheMutex() { static std::mutex lock; return lock; }
inline Page ReadCached(uint32_t app, bool& fresh)
{
    std::lock_guard lock(CacheMutex());
    Page page;
    const auto path = CachePath(app);
    uint64_t days = 0;
    page.available = Decode(app, ReadDocument(path, MaxCacheBytes), page.details);
    fresh = page.available && ghart::FileAgeDays(path, &days) && days < 7;
    if (!page.available) {
        // Earlier releases wrote eight hashed slots. Both legacy parsers match
        // the embedded app ID before exposing data, including after collisions.
        const auto slot = std::wstring(kLocalState) + L"nexia_store_" + std::to_wstring(app % 8);
        Parse(app, ReadDocument(slot + L".json", MaxDocument), page.details);
        if (page.details.description.empty())
            page.details.description = BasicDescription(app, ReadDocument(slot + L"_basic.json", MaxDocument));
        page.available = Useful(page.details);
    }
    page.saved = page.available;
    return page;
}
inline void Publish(uint32_t app, Page page)
{
    auto& st = State();
    std::lock_guard lock(st.mutex);
    if (st.wanted != app) return;
    // A late disk read or HTTP failure cannot replace an already rendered result.
    if (st.page && st.page->available && (!page.available || (page.saved && !st.page->saved))) return;
    st.page = std::make_shared<const Page>(std::move(page));
}

// Returns false only for transport failures, to pause background bulk requests.
inline bool Refresh(uint32_t app)
{
    if (!CanFetch(app)) return true;
    bool fresh = false;
    auto saved = ReadCached(app, fresh);
    if (fresh || !CanFetch(app)) {
        if (Readable(app)) Publish(app, std::move(saved));
        return true;
    }
    const std::string query = "{\"ids\":[{\"appid\":" + std::to_string(app) +
        "}],\"context\":{\"language\":\"english\",\"country_code\":\"US\"},"
        "\"data_request\":{\"include_basic_info\":true,\"include_reviews\":true,\"include_trailers\":true}}";
    Page current;
    const auto body = FetchDocument(std::string(ghart::kStoreApi) + ghart::UrlEncode(query));
    if (!Parse(app, body, current.details) || !CanFetch(app)) {
        if (Readable(app)) Publish(app, std::move(saved));
        return !body.empty();
    }
    if (current.details.description.empty()) {
        const auto basic = FetchDocument("https://store.steampowered.com/api/appdetails?filters=basic&l=english&appids=" + std::to_string(app));
        current.details.description = BasicDescription(app, basic);
    }
    if (!CanFetch(app)) return true;
    if (!Useful(current.details)) { Publish(app, std::move(saved)); return true; }
    FillMissing(current.details, saved.details);
    current.available = true;
    const auto record = Encode(app, current.details);
    if (record.size() <= MaxCacheBytes) {
        std::lock_guard lock(CacheMutex());
        ghrepo::WriteFileAtomic(CachePath(app), record);
    }
    Publish(app, std::move(current));
    return true;
}

// Caller holds the state lock. One anonymous fetch can already be in flight;
// the next one always serves the last selected game before resuming the shelf.
inline void StartFetch(Reader& st)
{
    if (st.fetching) return;
    st.fetching = true;
    try {
        std::thread([] {
            auto& state = State();
            for (;;) {
                uint32_t app;
                {
                    std::lock_guard lock(state.mutex);
                    if (state.priority) app = std::exchange(state.priority, 0u);
                    else if (state.next < state.library.size() && GetTickCount64() >= state.retryPrefetch)
                        app = state.library[state.next++];
                    else { state.fetching = false; return; }
                }
                bool ok = false;
                try { ok = Refresh(app); } catch (...) { if (Readable(app)) Publish(app, {}); }
                if (!ok) {
                    std::lock_guard lock(state.mutex);
                    state.retryPrefetch = GetTickCount64() + 60000;
                }
            }
        }).detach();
    } catch (...) {
        st.fetching = false;
        if (st.priority && st.priority == st.wanted && !st.page) st.page = std::make_shared<const Page>();
    }
}

inline void Prefetch(const std::vector<uint32_t>& apps)
{
    constexpr size_t limit = 8192;
    auto& st = State();
    std::lock_guard lock(st.mutex);
    const size_t count = (std::min)(apps.size(), limit);
    if (st.library.size() != count || !std::equal(st.library.begin(), st.library.end(), apps.begin())) {
        st.library.assign(apps.begin(), apps.begin() + count);
        st.next = 0;
    }
    if (st.next < count && GetTickCount64() >= st.retryPrefetch) StartFetch(st);
}

inline void Request(uint32_t app)
{
    if (!Readable(app)) return;
    auto& st = State();
    std::lock_guard lock(st.mutex);
    const auto now = GetTickCount64();
    if (st.wanted == app && now - st.requested < 60000) return;
    if (st.wanted != app) st.page.reset();
    st.wanted = st.disk = app;
    st.requested = now;
    st.priority = 0;
    if (st.reading) return;
    st.reading = true;
    try {
        std::thread([] {
            auto& state = State();
            for (;;) {
                uint32_t app;
                {
                    std::lock_guard lock(state.mutex);
                    app = std::exchange(state.disk, 0u);
                    if (!app) { state.reading = false; return; }
                }
                try {
                    if (!Readable(app)) continue;
                    bool fresh = false;
                    auto local = ReadCached(app, fresh);
                    const bool fetch = !fresh && CanFetch(app);
                    if (local.available || !fetch) Publish(app, std::move(local));
                    if (fetch) {
                        std::lock_guard lock(state.mutex);
                        if (app == state.wanted) { state.priority = app; StartFetch(state); }
                    }
                } catch (...) { Publish(app, {}); }
            }
        }).detach();
    } catch (...) {
        st.reading = false;
        if (!st.page) st.page = std::make_shared<const Page>();
    }
}

inline std::shared_ptr<const Page> Snapshot(uint32_t app)
{
    if (!Readable(app)) return {};
    auto& st = State();
    std::lock_guard lock(st.mutex);
    return st.wanted == app ? st.page : nullptr;
}
} // namespace ghstore
