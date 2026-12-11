// A selected catalog listing may be viewed before the player owns the game.
// Keep its public details in memory, separate from owned-game and travel caches.
// Include after the catalog and owned-store IO headers.
#pragma once
#include <memory>
#include <mutex>
#include <thread>

namespace ghproduct {
struct Page {
    ghstore::Details details;
    bool loading = false;
    bool failed = false;
};

struct Reader {
    std::mutex mutex;
    uint32_t selected = 0;
    std::shared_ptr<const Page> page;
    const std::shared_ptr<const Page> unavailable = std::make_shared<const Page>(Page{{}, false, true});
    bool running = false;
};
inline Reader& State()
{
    static auto* state = new Reader;
    return *state;
}

inline void ReadSelected()
{
    auto& st = State();
    std::unique_lock lock(st.mutex);
    while (st.page && st.page->loading) {
        const auto ticket = st.page;
        const uint32_t app = st.selected;
        lock.unlock();
        Page result;
        try {
            if (ghcatalog::Contains(app)) {
                const auto country = ghcatalog::Country();
                const auto response = ghstore::FetchItemMetadata(app, country);
                if (ghstore::Parse(app, response.body, result.details) && result.details.description.empty()) {
                    // Skip the second HTTP call when the player already chose a different card.
                    bool stillSelected;
                    { std::lock_guard guard(st.mutex); stillSelected = st.page == ticket; }
                    if (stillSelected && ghcatalog::Contains(app)) {
                        const auto basic = ghstore::FetchBasicDescription(app, country);
                        result.details.description = ghstore::BasicDescription(app, basic.body);
                    }
                }
            }
        } catch (...) {
            // A trailer or review can be usable even when the follow-up description fails.
        }
        result.failed = !ghstore::Useful(result.details);
        lock.lock();
        if (st.page == ticket) {
            try { st.page = std::make_shared<const Page>(std::move(result)); }
            catch (...) { st.page = st.unavailable; }
        }
    }
    st.running = false;
}

inline void Request(uint32_t app)
{
    if (!app || !ghcatalog::Contains(app)) return;
    auto& st = State();
    std::lock_guard lock(st.mutex);
    if (app == st.selected && st.page && !st.page->failed) return;
    st.selected = app;
    try { st.page = std::make_shared<const Page>(Page{{}, true, false}); }
    catch (...) { st.page = st.unavailable; return; }
    if (st.running) return;
    st.running = true;
    try { std::thread(ReadSelected).detach(); }
    catch (...) {
        st.running = false;
        st.page = st.unavailable;
    }
}

inline std::shared_ptr<const Page> Snapshot(uint32_t app)
{
    if (!app || !ghcatalog::Contains(app)) return {};
    auto& st = State();
    std::lock_guard lock(st.mutex);
    return app == st.selected ? st.page : nullptr;
}

inline void Clear()
{
    auto& st = State();
    std::lock_guard lock(st.mutex);
    st.selected = 0;
    st.page.reset();
}
} // namespace ghproduct
