// Included in the signed launcher after its existing private HTTPS transport.
#pragma once
#include "gh_gameplay_delivery.h"
#include <condition_variable>
#include <thread>

namespace ghgame {
struct Delivery {
    std::mutex mutex;
    std::condition_variable changed;
    Outbox queue;
    bool worker = false, dirty = false;

    static std::wstring Path() { return std::wstring(kLocalState) + L"NexiaGameplay1.bin"; }
    bool Save() {
        dirty = false;
        if (queue.Empty() && (DeleteFileW(Path().c_str()) || GetLastError()==ERROR_FILE_NOT_FOUND)) return true;
        return ghrepo::WriteFileAtomic(Path(),queue.Encode());
    }
    void Drain() noexcept {
        std::unique_lock lock(mutex);
        try {
            uint64_t retryAt = 0;
            for (;;) {
                if (dirty) Save();
                if (queue.Empty()) break;
                const auto row = queue.Oldest();
                if (!row.Eligible(g_luiCrashConsent.load(),LuiCrashNowSeconds())) {
                    queue.Remove(row.id); dirty = true; continue;
                }
                const auto tick = GetTickCount64();
                if (tick < retryAt) {
                    changed.wait_for(lock,std::chrono::milliseconds(retryAt-tick));
                    continue;
                }
                lock.unlock();
                ghcollect::HttpResponse reply;
                try {
                    reply = ghcollect::PostPrivate(ghcollect::kEndpoint.path,row.report.Json(),row.id,
                        [&](uint64_t key) {
                            return LuiCrashCollectionAllowed(key) && row.Eligible(key,LuiCrashNowSeconds());
                        },row.consent);
                } catch (...) {}
                lock.lock();
                if (queue.Empty() || queue.Oldest().id!=row.id) continue;
                if (ghcollect::AcceptedReceipt(reply.status,row.id,reply.receipt) ||
                    reply.status==400 || reply.status==409 || reply.status==413) {
                    queue.Remove(row.id);
                    dirty = true;
                } else retryAt = GetTickCount64()+60000;
            }
        } catch (...) { if (!lock.owns_lock()) lock.lock(); }
        worker = false;
    }
    void Wake() {
        dirty = true;
        if (worker) { changed.notify_one(); return; }
        std::thread sender([this]{ Drain(); });
        worker = true;
        sender.detach();
    }
    void Queue(const Report& r,uint64_t consent) {
        Pending p{LuiNewCrashId(),consent,LuiCrashNowSeconds(),r};
        std::lock_guard lock(mutex);
        if (!LuiCrashCollectionAllowed(consent) || !p.Eligible(consent,LuiCrashNowSeconds())) return;
        queue.Add(std::move(p));
        Wake();
    }
    void Restore() noexcept {
        try {
            std::lock_guard lock(mutex);
            std::vector<uint8_t> data;
            if (ghrepo::ReadFileAll(Path(),data,Outbox::maxBytes)) {
                queue.Restore(data,g_luiCrashConsent.load(),LuiCrashNowSeconds());
                Wake();
            }
        } catch (...) {}
    }
    bool Revoke() {
        std::lock_guard lock(mutex);
        queue = {};
        changed.notify_one();
        return Save();
    }
};
// Like the private crash sender, uploads can outlive a guest. Do not destroy
// synchronization primitives while the OS is terminating worker threads.
static Delivery& Sender() { static auto* sender = new Delivery; return *sender; }

// The sampling thread has no dependency on guest or UI progress. It never
// performs HTTP. Exit signals it immediately and snapshots before map reset.
class Monitor {
    std::mutex mutex;
    std::condition_variable changed;
    bool stop = false;
    std::thread sampler;
public:
    ~Monitor() { if (sampler.joinable()) Finish(); }
    void Start(uint32_t app,uint64_t start) noexcept {
        const auto consent = g_luiCrashConsent.load();
        if (!LuiCrashCollectionAllowed(consent)) return;
        try {
            const auto version = GhOwnPackageVersion();
            g_gameSignals.Pause(8,false);
            g_gameSignals.Begin();
            stop = false;
            sampler = std::thread([this,app,start,consent,version]{
                try {
                    Sampler tracker(ghsession::KnownTitle(app),version,start);
                    for (;;) {
                        std::unique_lock lock(mutex);
                        const bool end = changed.wait_for(lock,std::chrono::milliseconds(500),[this]{return stop;});
                        lock.unlock();
                        if (!LuiCrashCollectionAllowed(consent)) break;
                        auto sample = g_gameSignals.Read();
                        sample.evidence = g_liveSequence.Snapshot();
                        if (app==70) sample.details = g_liveSequence.Details();
                        if (app==4000) sample.details = GmodDetails(g_gmodMenuProgress.load(),
                                                                    GhGmodMultiplayerProgress());
                        if (app==322170) sample.details = g_gameSignals.glMode.load();
                        {
                            std::unique_lock padLock(g_padMutex,std::try_to_lock);
                            if (padLock) sample.pad = g_padConnected ? Pad::Connected : Pad::Absent;
                        }
                        const auto r = tracker.Tick(GetTickCount64(),sample,g_gameSignals.paused.load()!=0,end);
                        if (r) Sender().Queue(*r,consent);
                        if (end) break;
                    }
                } catch (...) {}
            });
        } catch (...) { g_gameSignals.enabled = false; }
    }
    void Finish() noexcept {
        g_gameSignals.enabled = false;
        if (!sampler.joinable()) return;
        { std::lock_guard lock(mutex); stop = true; }
        changed.notify_one();
        sampler.join();
    }
};
}
