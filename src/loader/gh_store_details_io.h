// Included by the experimental launcher. One anonymous metadata fetch can run
// at once; navigating rapidly replaces the waiting request instead of piling up threads.
#pragma once
#include "gh_store_details.h"

namespace ghstore {
struct Page {
    Details details;
    bool available = false, saved = false;
};
struct Reader {
    std::mutex mutex;
    uint32_t wanted = 0, shown = 0;
    bool running = false;
    ULONGLONG updated = 0;
    std::shared_ptr<const Page> page;
};
inline Reader& State() { static auto* state = new Reader; return *state; }

inline bool Owned(uint32_t app)
{
    std::lock_guard lock(ghart::g_art.mu);
    return app && ghart::Allowed(app);
}

inline std::string ReadDocument(const std::wstring& path)
{
    std::vector<uint8_t> b;
    if (!ghrepo::ReadFileAll(path, b, MaxDocument)) return {};
    return {b.begin(), b.end()};
}

inline std::string FetchDocument(const std::string& url)
{
    std::vector<uint8_t> b;
    std::string why;
    if (!ghrepo::HttpGet(url, MaxDocument, &b, nullptr, nullptr, nullptr, why)) return {};
    return {b.begin(), b.end()};
}

inline bool Publish(uint32_t app, std::shared_ptr<const Page> value)
{
    auto& st = State();
    std::lock_guard lock(st.mutex);
    if (app != st.wanted) return false;
    st.page = std::move(value);
    st.shown = app;
    st.updated = GetTickCount64();
    return true;
}

inline void Load(uint32_t app)
{
    if (!Owned(app)) return;
    // Fixed disk budget and identity-checked records. Other accounts cannot see
    // cached store text unless the current library independently owns the title.
    auto slot = std::wstring(kLocalState) + L"nexia_store_" + std::to_wstring(app % 8);
    auto read = std::make_shared<Page>();
    read->available = Parse(app, ReadDocument(slot + L".json"), read->details);
    if (read->available) {
        if (read->details.description.empty())
            read->details.description = BasicDescription(app, ReadDocument(slot + L"_basic.json"));
        read->saved = true;
        if (!Publish(app, read)) return;
    }
    const std::string query = "{\"ids\":[{\"appid\":" + std::to_string(app) +
        "}],\"context\":{\"language\":\"english\",\"country_code\":\"US\"},"
        "\"data_request\":{\"include_basic_info\":true,\"include_reviews\":true,\"include_trailers\":true}}";
    auto fresh = std::make_shared<Page>();
    const std::string body = FetchDocument(std::string(ghart::kStoreApi) + ghart::UrlEncode(query));
    if (!Parse(app, body, fresh->details)) {
        if (!read->available) Publish(app, read);
        return;
    }
    if (!Owned(app)) return;
    ghrepo::WriteFileAtomic(slot + L".json", body);
    fresh->available = true;
    if (fresh->details.description.empty()) {
        const std::string basic = FetchDocument("https://store.steampowered.com/api/appdetails?filters=basic&l=english&appids=" + std::to_string(app));
        fresh->details.description = BasicDescription(app, basic);
        if (!fresh->details.description.empty()) ghrepo::WriteFileAtomic(slot + L"_basic.json", basic);
        else if (read->available) fresh->details.description = read->details.description;
    }
    Publish(app, fresh);
}

inline void Request(uint32_t app)
{
    if (!Owned(app)) return;
    auto& st = State();
    std::lock_guard lock(st.mutex);
    if (st.wanted == app && (st.running || (st.shown == app && GetTickCount64() - st.updated < 60000))) return;
    st.wanted = app;
    if (st.shown != app) st.page.reset();
    if (st.running) return;
    st.running = true;
    try {
        std::thread([] {
            auto& st = State();
            for (;;) {
                uint32_t app;
                { std::lock_guard lock(st.mutex); app = st.wanted; }
                try { Load(app); } catch (...) { Publish(app, std::make_shared<Page>()); }
                std::lock_guard lock(st.mutex);
                if (app == st.wanted) { st.running = false; return; }
            }
        }).detach();
    } catch (...) { st.running = false; st.page = std::make_shared<Page>(); st.shown = app; }
}

inline std::shared_ptr<const Page> Snapshot(uint32_t app)
{
    auto& st = State();
    std::lock_guard lock(st.mutex);
    return st.shown == app ? st.page : nullptr;
}
} // namespace ghstore
