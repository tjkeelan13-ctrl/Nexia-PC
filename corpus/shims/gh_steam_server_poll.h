// GMod consumes listener notifications, while some clients (including
// Facepunch's public ServerList) read the signed-in directory directly.
// If no notification comes, reconcile the SAME request with Steam's rows.
// No list of addresses, extra queries, new filters or background callbacks.
// Only used by gh_steam_server_browser.h in the existing x64 bridge.

struct GhListLock {
    GhListLock() { gh_cb_lock(); }  // recursive, shared with native game dispatch
    ~GhListLock() { gh_cb_unlock(); }
};

// Public x64 server row prefix: two ports and an IPv4 address (8 bytes),
// ping (4 bytes), then a one-byte success flag. Never copy the network data.
static bool gh_list_success(const void* item) {
    if (!item) return false;
#ifdef _MSC_VER
    __try {
#endif
        return static_cast<const uint8_t*>(item)[12] == 1;
#ifdef _MSC_VER
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
#endif
}

static thread_local unsigned g_gh_list_callbacks;
struct GhInternetList {
    static constexpr int limit = 65536;
    void* const* methods{};  // three listener methods
    std::atomic<uint32_t> owner{};
    void *target{}, *handle{}, *recipient{};
    uint64_t generation{}, started{}, nextTick{}, settled{};
    uint64_t seen[limit/64]{};
    int count{}, cursor{}, result{};
    bool running{}, cancelled{}, nativeEnd{}, finalPass{}, activeSeen{}, any{};

    void restart() {
        ++generation;
        started = GetTickCount64();
        nextTick = started + 100;
        settled = 0;
        count = cursor = result = 0;
        running = true;
        cancelled = nativeEnd = finalPass = activeSeen = any = false;
        memset(seen, 0, sizeof(seen));
    }
    void stop() {
        ++generation;
        running = false;
        cancelled = true;
    }
    void detach() {
        stop();
        owner.store(0);
        recipient = handle = target = nullptr;
    }
    bool current(void* h) const {
        return h && h == handle && recipient && !cancelled;
    }
    bool delivered(int index) const {
        return index >= 0 && index < limit && (seen[index/64] & (uint64_t(1) << (index%64)));
    }
    void notify(int index, bool success) {
        if (index < 0 || delivered(index) || (!running && index >= limit)) return;
        if (index < limit) seen[index/64] |= uint64_t(1) << (index%64);
        any |= success;
        // Mark first. A callback may cancel, release or restart this request.
        ++g_gh_list_callbacks;
        gh_vcallv(recipient, success ? 0 : 1, handle, index);
        --g_gh_list_callbacks;
    }
    static void onRow(void* cookie, void* h, int i) {
        auto* list = static_cast<GhInternetList*>(cookie);
        if (list->owner.load() != GetCurrentThreadId()) return;
        GhListLock lock;
        if (list->current(h)) list->notify(i,true);
    }
    static void onFailure(void* cookie, void* h, int i) {
        auto* list = static_cast<GhInternetList*>(cookie);
        if (list->owner.load() != GetCurrentThreadId()) return;
        GhListLock lock;
        if (list->current(h)) list->notify(i,false);
    }
    static void onEnd(void* cookie, void* h, int code) {
        auto* list = static_cast<GhInternetList*>(cookie);
        if (list->owner.load() != GetCurrentThreadId()) return;
        GhListLock lock;
        if (!list->current(h) || !list->running || list->nativeEnd) return;
        // Drain any missed replies before delivering a single completion.
        list->nativeEnd = true;
        list->result = code;
        list->nextTick = 0;
    }
    void complete() {
        running = false;
        // No more callbacks for this pass. Explicit per-row refreshes open
        // only their requested index again, even after a silent fallback.
        memset(seen,0xff,sizeof(seen));
        gh_directory_note(kGhListComplete);
        const int status = nativeEnd ? result : (any ? 0 : (count ? 1 : 2));
        gh_vcallv(recipient, 2, handle, status);
    }
    void advance(uint64_t now) {
        if (!running || !handle || owner.load() != GetCurrentThreadId() || now < nextTick) return;
        gh_directory_note(kGhListPump);
        const auto token = generation;
        nextTick = now + 16;
        // IsRefreshing can report false before the initial directory response.
        // Require a stable count and a settling interval at the end. If Steam
        // never acknowledges any activity, leave an empty request 10 seconds.
        const bool active = !nativeEnd && gh_vcall<bool>(target,10,true,handle);
        if (token != generation) return;
        const int total = gh_vcall<int>(target,11,-1,handle);
        if (token != generation) return;
        if (total > 0) gh_directory_note(total >= 100 ? (kGhRows|kGhHundredRows) : kGhRows);
        if (total < 0 || total > limit) {
            // Preserve native notification semantics for unknown or very large lists.
            if (nativeEnd) complete();
            return;
        }
        activeSeen |= active;
        if (active || total != count) { settled = 0; finalPass = false; }
        count = total;
        if (!active && !settled) settled = now;
        const bool stable = !active && now - settled >= 250 &&
            (activeSeen || count > 0 || now - started >= 10000);
        if (!finalPass && (nativeEnd || stable)) { finalPass = true; cursor = 0; }
        if (cursor >= count) cursor = 0;
        // Bound work even if thousands of replies arrive at once. A pending
        // row can become successful on a later pass; don't mark it prematurely.
        int checked = 0, sent = 0;
        for (int n=0; cursor<count && n<512 && checked<64 && sent<16; ++n) {
            const int index = cursor++;
            if (delivered(index)) continue;
            ++checked;
            const auto* detail = gh_vcall<void*>(target,7,nullptr,handle,index);
            if (token != generation) return;
            if (gh_list_success(detail)) {
                gh_directory_note(kGhDetail);
                notify(index,true);
                if (token != generation) return;
                ++sent;
            }
        }
        if (cursor == count && finalPass) complete();
    }
};

// The engine can retain the listener until ReleaseRequest. Keep each listener
// address stable and distinguish a reused request handle by generation.
static GhInternetList g_gh_lists[4];
static std::atomic<unsigned> g_gh_live_lists{};
static void* gh_start_internet(void* target, AppId_t app, void** filters, uint32_t count, void* cb) {
    static void* const methods[] = {
        (void*)&GhInternetList::onRow, (void*)&GhInternetList::onFailure, (void*)&GhInternetList::onEnd
    };
    GhListLock lock;
    for (auto& list : g_gh_lists) {
        if (list.recipient) continue;
        list.methods = methods;
        list.recipient = cb;
        list.owner.store(GetCurrentThreadId());
        list.target = target;
        list.restart();
        list.handle = gh_vcall<void*>(target,0,nullptr,app,filters,count,static_cast<void*>(&list));
        if (!list.handle) list.detach();
        else ++g_gh_live_lists;
        return list.handle;
    }
    // Additional requests still have the unmodified Steam listener path.
    return gh_vcall<void*>(target,0,nullptr,app,filters,count,cb);
}
enum class GhListAction { Release, Cancel, Restart, RefreshOne };
static void gh_manage_list(void* target, void* handle, GhListAction action, int index = -1) {
    if (!handle || !g_gh_live_lists.load()) return;
    GhListLock lock;
    for (auto& list : g_gh_lists) {
        if (list.target != target || list.handle != handle) continue;
        if (action == GhListAction::Release) {
            list.detach();
            --g_gh_live_lists;
        } else if (action == GhListAction::Cancel) list.stop();
        else if (action == GhListAction::Restart) list.restart();
        else if (index >= 0 && index < GhInternetList::limit)
            list.seen[index/64] &= ~(uint64_t(1) << (index%64));
        break;
    }
}
static void gh_close_internet_lists() {
    g_gh_session_directory.store(nullptr);
    if (!g_gh_live_lists.load()) return;
    GhListLock lock;
    for (auto& list : g_gh_lists) {
        if (!list.handle) continue;
        void *target = list.target, *h = list.handle;
        list.detach();
        --g_gh_live_lists;
        if (g_gh_engine_state == 2 && g_gh_real_steamid) gh_vcallv(target,6,h);
    }
}
static void gh_pump_internet_lists() {
    if (!g_gh_live_lists.load() || g_gh_engine_state != 2 || !g_gh_real_steamid) return;
    GhListLock lock;
    static thread_local bool busy;
    if (busy || g_gh_list_callbacks) return;
    busy = true;
    const auto now = GetTickCount64();
    for (auto& list : g_gh_lists) list.advance(now);
    busy = false;
}
