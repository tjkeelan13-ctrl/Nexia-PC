#pragma once
#include <atomic>
#include <cstdint>
#include <charconv>
#include <string_view>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <algorithm>
#include <functional>
#include <vector>

// Independent install jobs outlive their progress screen and the guest being played.
namespace ghdownload {
enum class Result { Queued, Running, Installed, Stopped, Failed };

inline bool ParseTicket(std::string_view text, std::string_view& account, uint32_t& app, bool& verify) {
    constexpr std::string_view suffix = "\nverify";
    verify = text.ends_with(suffix);
    if (verify) text.remove_suffix(suffix.size());
    if (text.size() < 66 || text.size() > 75 || text[64] != '\n') return false;
    account = text.substr(0, 64);
    if (account.find_first_not_of("0123456789abcdef") != account.npos || text[65] == '0') return false;
    const auto end = text.data() + text.size();
    auto parsed = std::from_chars(text.data() + 65, end, app);
    return parsed.ec == std::errc{} && parsed.ptr == end && app != 0;
}

// A saved order matches one generation of each ticket. A later install of the
// same game must take its ordinary FIFO position.
struct TicketId {
    uint32_t app;
    uint64_t written;
};

inline constexpr size_t MaxPending = 16;
inline std::vector<TicketId> ParseOrder(std::string_view text) {
    std::vector<TicketId> rows;
    while (!text.empty()) {
        if (rows.size() == MaxPending) return {};
        TicketId ticket{};
        const char* end = text.data() + text.size();
        const auto app = std::from_chars(text.data(), end, ticket.app);
        if (app.ec != std::errc{} || !ticket.app || app.ptr == end || *app.ptr != ' ') return {};
        const auto stamp = std::from_chars(app.ptr + 1, end, ticket.written);
        if (stamp.ec != std::errc{} || !ticket.written || stamp.ptr == end || *stamp.ptr != '\n') return {};
        if (std::any_of(rows.begin(), rows.end(), [&](TicketId row) { return row.app == ticket.app; })) return {};
        rows.push_back(ticket);
        text.remove_prefix(stamp.ptr + 1 - text.data());
    }
    return rows;
}

// Hold a Steam CM lease until the account-specific metadata or login finishes.
// UI callers can present frames and handle B. Workers can cancel without a socket.
template<class Wait>
bool WaitForSession(std::unique_lock<std::timed_mutex>& lease, Wait wait) {
    while (!lease.try_lock()) if (!wait()) return false;
    return true;
}

template<class Progress>
struct Job {
    const uint32_t app;
    const bool fast;
    std::atomic<bool> stop{false};
    std::atomic<bool> metadataFinished{false};
    std::atomic<bool> signedOut{false};

    Job(uint32_t id, bool fastDownloads, Progress initial)
        : app(id), fast(fastDownloads), progress(std::move(initial)) {}

    template<class F> void Update(F edit) {
        std::lock_guard lock(mutex);
        edit(progress);
    }

    std::pair<Result, Progress> Read() const {
        std::lock_guard lock(mutex);
        return {result, progress};
    }
    // Only a visible view updates presentation state. Read the counters and
    // terminal result under the same lock as the worker's completion signal.
    template<class F> auto Present(F renderSnapshot) {
        std::lock_guard lock(mutex);
        return renderSnapshot(result, progress);
    }
    std::function<void()> onSettled;
    bool Running() const {
        std::lock_guard lock(mutex);
        return result == Result::Running || result == Result::Queued;
    }
    Result Status() const { std::lock_guard lock(mutex); return result; }
    void Begin() { std::lock_guard lock(mutex); result = Result::Running; }
    void Finish(bool ok) {
        if (onSettled) { onSettled(); onSettled = {}; }
        std::lock_guard lock(mutex);
        // Completion wins a late cancel after the installer committed its marker.
        result = ok ? Result::Installed : stop.load() ? Result::Stopped : Result::Failed;
    }
private:
    mutable std::mutex mutex;
    Progress progress;
    Result result = Result::Queued;
};

template<class Progress> class BackgroundDownload {
    using Transfer = Job<Progress>;
    using Task = std::function<bool(Transfer&)>;
    struct Entry { std::shared_ptr<Transfer> job; Task acquire; };
    struct State {
        std::mutex mutex;
        std::vector<Entry> entries;
        unsigned running = 0;
        uint64_t revision = 0;
    };
    std::shared_ptr<State> state = std::make_shared<State>();

    // Called under State::mutex. Only the two running jobs own threads.
    static void Dispatch(const std::shared_ptr<State>& s) {
        for (auto& entry : s->entries) {
            if (s->running >= MaxRunning) break;
            if (!entry.acquire) continue;
            auto job = entry.job;
            job->Begin();
            try {
                std::thread([s, job, task = std::move(entry.acquire)]() mutable {
                    bool ok = false;
                    try { if (!job->stop.load()) ok = task(*job); } catch (...) {}
                    std::lock_guard lock(s->mutex);
                    job->Finish(ok);
                    --s->running;
                    ++s->revision;
                    Dispatch(s);
                }).detach();
                ++s->running;
            } catch (...) { job->Finish(false); ++s->revision; }
            entry.acquire = nullptr;
        }
    }
public:
    static constexpr unsigned MaxRunning = 2;
    static constexpr size_t MaxPending = ghdownload::MaxPending;
    std::vector<std::shared_ptr<Transfer>> Snapshot() const {
        std::lock_guard lock(state->mutex);
        std::vector<std::shared_ptr<Transfer>> result;
        result.reserve(state->entries.size());
        for (const auto& e : state->entries) result.push_back(e.job);
        return result;
    }
    std::shared_ptr<Transfer> Find(uint32_t app) const {
        std::lock_guard lock(state->mutex);
        for (const auto& e : state->entries) if (e.job->app == app) return e.job;
        return {};
    }
    std::shared_ptr<Transfer> Current() const {
        std::lock_guard lock(state->mutex);
        for (const auto& e : state->entries) if (e.job->Running() && !e.job->signedOut) return e.job;
        return state->entries.empty() ? nullptr : state->entries.back().job;
    }
    uint64_t Revision() const { std::lock_guard lock(state->mutex); return state->revision; }
    bool Active(uint32_t app = 0) const {
        std::lock_guard lock(state->mutex);
        return std::any_of(state->entries.begin(),state->entries.end(),[app](const auto& e) {
            return (!app || e.job->app == app) && e.job->Running();
        });
    }
    bool Full() const {
        std::lock_guard lock(state->mutex);
        return size_t(std::count_if(state->entries.begin(), state->entries.end(),
            [](const auto& e) { return e.job->Running(); })) >= MaxPending;
    }
    unsigned WaitingPosition(uint32_t app) const {
        std::lock_guard lock(state->mutex);
        unsigned position = 0;
        for (const auto& e : state->entries) {
            if (!e.acquire) continue;
            ++position;
            if (e.job->app == app) return position;
        }
        return 0;
    }
    bool DownloadNext(uint32_t app) {
        std::lock_guard lock(state->mutex);
        auto& entries = state->entries;
        auto first = std::find_if(entries.begin(), entries.end(), [](const Entry& e) { return bool(e.acquire); });
        auto selected = std::find_if(first, entries.end(), [app](const Entry& e) {
            return e.acquire && e.job->app == app;
        });
        if (selected == entries.end() || selected == first) return false;
        std::rotate(first, selected, selected + 1);
        ++state->revision;
        return true;
    }
    void Cancel(uint32_t app) {
        std::lock_guard lock(state->mutex);
        for (auto& e : state->entries) {
            if (e.job->app != app || !e.job->Running()) continue;
            e.job->stop = true;
            if (e.acquire) {
                e.acquire = nullptr;
                e.job->Finish(false);
                ++state->revision;
            }
            return;
        }
    }
    template<class F>
    bool Start(uint32_t app, bool fast, Progress initial, F acquire, std::function<void()> onSettled = {}) {
        if (!app) return false;
        std::lock_guard lock(state->mutex);
        auto& entries = state->entries;
        size_t pending = 0;
        for (const auto& e : entries) if (e.job->Running()) {
            if (e.job->app == app) return false;
            ++pending;
        }
        if (pending >= MaxPending) return false;
        entries.erase(std::remove_if(entries.begin(), entries.end(), [app](const auto& e) { return e.job->app == app; }), entries.end());
        // Keep a bounded set of settled jobs for the library/guide to observe.
        if (entries.size() >= 2 * MaxPending) {
            auto done = std::find_if(entries.begin(), entries.end(), [](const auto& e) { return !e.job->Running(); });
            if (done != entries.end()) entries.erase(done);
        }
        auto job = std::make_shared<Transfer>(app, fast, std::move(initial));
        job->onSettled = std::move(onSettled);
        entries.push_back({job, std::move(acquire)});
        ++state->revision;
        Dispatch(state);
        return true;
    }
};
} // namespace ghdownload
