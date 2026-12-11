// Disk reads have their own worker so a visible game's saved details never
// wait for an earlier title's HTTP response. Public store HTTP is single-flight.
#pragma once
#include "gh_store_details.h"
#include <chrono>
#include <utility>
#include <condition_variable>
#include <deque>
#include <optional>

namespace ghstore {
struct Page {
    Details details;
    bool available = false, saved = false, fromDisk = false;
    std::optional<uint64_t> savedAge;
    uint32_t revision = 0;
};
struct Reader {
    std::mutex mutex;
    uint32_t wanted = 0, disk = 0, priority = 0;
    bool reading = false, fetching = false;
    std::condition_variable wake;
    ULONGLONG requested = 0, serviceAt = 0, bulkAt = 0, backoff = 0, scanAt = 0;
    uint64_t generation = 0;
    std::deque<uint32_t> retry;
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
inline std::wstring CachePath(uint32_t app, const std::wstring& dir = kLocalState)
{
    return dir + L"nexia_store_app_" + std::to_wstring(app) + L".json";
}
inline std::string ReadDocument(const std::wstring& path, size_t limit)
{
    std::vector<uint8_t> b;
    if (!ghrepo::ReadFileAll(path, b, limit)) return {};
    return {b.begin(), b.end()};
}
struct Reply {
    std::string body;
    bool retry = false;
};
inline Reply FetchDocument(const std::string& url)
{
    Reply reply;
    DWORD status = 0;
    std::string why;
    const bool received = ghrepo::HttpRequest(L"GET", url, {}, {}, MaxDocument, &reply.body, &status, why);
    if (!received || status != 200) {
        reply.body.clear();
        // A permanently oversized listing can't be repaired by retrial.
        reply.retry = why != "response larger than expected" &&
                      (!received || !status || status == 408 || status == 429 || status >= 500);
    }
    return reply;
}

inline Reply FetchItemMetadata(uint32_t app, const std::string& country = "US")
{
    const std::string query = "{\"ids\":[{\"appid\":" + std::to_string(app) +
        "}],\"context\":{\"language\":\"english\",\"country_code\":\"" + country + "\"},"
        "\"data_request\":{\"include_basic_info\":true,\"include_reviews\":true,\"include_trailers\":true}}";
    return FetchDocument(std::string(ghart::kStoreApi) + ghart::UrlEncode(query));
}
inline Reply FetchBasicDescription(uint32_t app, const std::string& country = {})
{
    const auto region = country.empty() ? std::string{} : "&cc=" + country;
    return FetchDocument("https://store.steampowered.com/api/appdetails?filters=basic&l=english" + region +
                         "&appids=" + std::to_string(app));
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
inline std::string Encode(uint32_t app, const Details& d, bool retryDescription = false, uint32_t revision = 0)
{
    auto quoted = [](const std::string& s) { return "\"" + ghrepo::JsonEsc(s) + "\""; };
    std::string doc = "{\"version\":1,\"app\":" + std::to_string(app) +
        ",\"revision\":" + std::to_string(revision) + ",\"description\":" + quoted(d.description) + ",\"developer\":" + quoted(d.developer) +
        ",\"publisher\":" + quoted(d.publisher) + ",\"count\":" + std::to_string(d.reviewCount) +
        ",\"positive\":" + std::to_string(d.positive) + ",\"label\":" + quoted(d.reviewLabel) +
        ",\"trailers\":[";
    for (size_t i = 0; i < d.trailers.size(); ++i) {
        if (i) doc += ',';
        doc += "{\"name\":" + quoted(d.trailers[i].name) + ",\"url\":" + quoted(d.trailers[i].url) + "}";
    }
    return doc + (retryDescription ? "],\"retry_description\":true}" : "]}");
}

inline bool Decode(uint32_t app, const std::string& doc, Details& out, bool* retryDescription = nullptr, uint32_t* revision = nullptr)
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
    const auto rev = Number(root.get("revision"));
    if (revision) *revision = rev > 0 && rev <= UINT32_MAX ? static_cast<uint32_t>(rev) : 0;
    const auto* retry = root.get("retry_description");
    if (retryDescription) *retryDescription = d.description.empty() && retry && retry->isBool() && retry->b;
    out = std::move(d);
    return true;
}
// The Win32 reader only shares read access. Keep our read handles closed
// during atomic replacement, including when prefetch and the disk worker meet.
inline std::mutex& CacheMutex() { static std::mutex lock; return lock; }
inline std::wstring DevelopmentStore() { return std::wstring(kDevRoot) + L"gh_store\\"; }

inline Page ReadCached(uint32_t app, bool& fresh)
{
    std::lock_guard lock(CacheMutex());
    Page page;
    fresh = false;
    uint64_t latest = 0;
    // Storage can change between launches. A newer valid fallback wins even
    // if an older development-drive record becomes readable again.
    for (const auto& dir : {DevelopmentStore(), std::wstring(kLocalState)}) {
        const auto path = CachePath(app, dir);
        uint64_t days = 0, modified = 0;
        if (!ghart::FileAgeDays(path, &days, &modified)) continue;
        Details details;
        bool incomplete = false;
        uint32_t revision;
        if (!Decode(app, ReadDocument(path, MaxCacheBytes), details, &incomplete, &revision)) continue;
        // Upgrades can leave two records on filesystems with different clock
        // precision. Each successful refresh advances the stored revision.
        if (page.available && (revision < page.revision || (revision == page.revision && modified <= latest))) continue;
        page.revision = revision;
        page.details = std::move(details);
        page.available = true;
        page.savedAge = days;
        latest = modified;
        fresh = days < 7 && !incomplete;
    }
    if (!page.available) {
        // Earlier releases wrote eight hashed slots. Both parsers verify the
        // embedded app ID; a colliding slot is never evidence of a saved page.
        const auto slot = std::wstring(kLocalState) + L"nexia_store_" + std::to_wstring(app % 8);
        const auto primary = slot + L".json";
        uint64_t days;
        Parse(app, ReadDocument(primary, MaxDocument), page.details);
        if (Useful(page.details) && ghart::FileAgeDays(primary, &days)) page.savedAge = days;
        if (page.details.description.empty()) {
            const auto basic = slot + L"_basic.json";
            page.details.description = BasicDescription(app, ReadDocument(basic, MaxDocument));
            if (!page.details.description.empty() && ghart::FileAgeDays(basic, &days) &&
                (!page.savedAge || *page.savedAge > days)) page.savedAge = days;
        }
        page.available = Useful(page.details);
    }
    page.fromDisk = true;
    page.saved = page.available;
    return page;
}
inline bool HaveStorage(size_t bytes)
{
    return ghart::HasTravelSpace(kDevRoot, ghart::kTravelReserveDev, bytes) ||
           ghart::HasTravelSpace(kLocalState, ghart::kTravelReserveLocal, bytes);
}
inline bool SaveRecord(uint32_t app, const std::string& record)
{
    if (record.size() > MaxCacheBytes) return false;
    std::lock_guard lock(CacheMutex());
    if (ghart::HasTravelSpace(kDevRoot, ghart::kTravelReserveDev, record.size())) {
        const auto dev = DevelopmentStore();
        CreateDirectoryW(dev.substr(0, dev.size() - 1).c_str(), nullptr);
        if (ghrepo::WriteFileAtomic(CachePath(app, dev), record)) return true;
    }
    return ghart::HasTravelSpace(kLocalState, ghart::kTravelReserveLocal, record.size()) &&
           ghrepo::WriteFileAtomic(CachePath(app), record);
}

inline void Publish(uint32_t app, Page page)
{
    auto& st = State();
    std::lock_guard lock(st.mutex);
    if (st.wanted != app) return;
    // A late disk read or HTTP failure cannot replace an already rendered result.
    if (st.page && st.page->available && (!page.available || (page.fromDisk && !st.page->fromDisk))) return;
    st.page = std::make_shared<const Page>(std::move(page));
}

enum class Result { Cached, Checked, RetryService, RetryStorage, RetryTransfer };

inline Result Refresh(uint32_t app, bool foreground = false)
{
    if (!CanFetch(app)) return Result::Cached;
    bool fresh = false;
    auto saved = ReadCached(app, fresh);
    if (fresh || !CanFetch(app)) {
        if (Readable(app)) Publish(app, std::move(saved));
        return Result::Cached;
    }
    if (!foreground && !HaveStorage(MaxCacheBytes)) return Result::RetryStorage;
    Page current;
    const auto reply = FetchItemMetadata(app);
    if (!Parse(app, reply.body, current.details) || !CanFetch(app)) {
        if (Readable(app)) Publish(app, std::move(saved));
        return reply.retry ? Result::RetryService : Result::Checked;
    }
    bool retryDescription = false;
    if (current.details.description.empty()) {
        const auto basic = FetchBasicDescription(app);
        current.details.description = BasicDescription(app, basic.body);
        retryDescription = basic.retry && saved.details.description.empty();
    }
    if (!CanFetch(app)) return Result::Cached;
    if (!Useful(current.details)) {
        Publish(app, std::move(saved));
        return retryDescription ? Result::RetryService : Result::Checked;
    }
    if (!foreground && ghart::TransfersActive()) return Result::RetryTransfer;
    FillMissing(current.details, saved.details);
    current.available = true;
    current.revision = saved.revision == UINT32_MAX ? saved.revision : saved.revision + 1;
    current.saved = SaveRecord(app, Encode(app, current.details, retryDescription, current.revision));
    if (current.saved) current.savedAge = 0;
    const bool written = current.saved;
    Publish(app, std::move(current));
    if (!written) return Result::RetryStorage;
    return retryDescription ? Result::RetryService : Result::Checked;
}

// One anonymous request at a time. A visible title gets the next slot. A
// transient failure defers that ID behind other games and wakes automatically
// after backoff, including when the user stays on the dashboard.
inline void StartFetch(Reader& st)
{
    st.wake.notify_one();
    if (st.fetching) return;
    st.fetching = true;
    try {
        std::thread([] {
            auto& state = State();
            std::unique_lock lock(state.mutex);
            for (;;) {
                if (!state.priority && state.next == state.library.size() && state.retry.empty()) {
                    state.fetching = false;
                    return;
                }
                if (!state.priority && ghart::TransfersActive()) {
                    state.wake.wait_for(lock, std::chrono::seconds(2));
                    continue;
                }
                const auto now = GetTickCount64();
                const auto allowedAt = state.priority ? state.serviceAt : (std::max)(state.serviceAt, state.bulkAt);
                if (now < allowedAt) {
                    state.wake.wait_for(lock, std::chrono::milliseconds(allowedAt - now));
                    continue;
                }
                const auto generation = state.generation;
                const bool foreground = state.priority != 0;
                uint32_t app = std::exchange(state.priority, 0u);
                if (!app) {
                    if (state.next < state.library.size()) app = state.library[state.next++];
                    else { app = state.retry.front(); state.retry.pop_front(); }
                }
                lock.unlock();
                Result result = Result::RetryService;
                try { result = Refresh(app, foreground); } catch (...) { if (Readable(app)) Publish(app, {}); }
                lock.lock();
                const auto finished = GetTickCount64();
                if (result == Result::RetryService) {
                    state.backoff = state.backoff ? (std::min)(state.backoff * 2, ULONGLONG{300000}) : 60000;
                    state.serviceAt = finished + state.backoff;
                } else if (result == Result::RetryStorage) {
                    // Disk pressure pauses the unattended shelf. The selected
                    // page can still show live data while there is no room.
                    state.bulkAt = finished + 60000;
                } else if (result == Result::Checked) {
                    state.backoff = 0;
                    state.serviceAt = finished + 1750;
                }
                if (generation == state.generation && result != Result::Cached && result != Result::Checked &&
                    std::find(state.retry.begin(), state.retry.end(), app) == state.retry.end())
                    state.retry.push_back(app);
            }
        }).detach();
    } catch (...) {
        st.fetching = false;
        if (st.priority && st.priority == st.wanted && !st.page) st.page = std::make_shared<const Page>();
    }
}

inline void Prefetch(const std::vector<uint32_t>& apps)
{
    auto& st = State();
    std::lock_guard lock(st.mutex);
    const auto now = GetTickCount64();
    if (st.library != apps || now >= st.scanAt) {
        st.library = apps;
        st.next = 0;
        st.retry.clear();
        ++st.generation;
        st.scanAt = now + 86400000;
        st.wake.notify_one();
    }
    if (st.next < st.library.size() || !st.retry.empty()) StartFetch(st);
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
