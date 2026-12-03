#pragma once
#include <atomic>
#include <cstdint>
#include <charconv>
#include <string_view>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

// One in-process writer. The UI can enter a guest without transferring ownership
// of this worker or its callback state to that guest.
namespace ghdownload {
enum class Result { Running, Installed, Stopped, Failed };

inline bool ParseTicket(std::string_view text, std::string_view& account, uint32_t& app) {
    if (text.size() < 66 || text.size() > 75 || text[64] != '\n') return false;
    account = text.substr(0, 64);
    if (account.find_first_not_of("0123456789abcdef") != account.npos || text[65] == '0') return false;
    const auto end = text.data() + text.size();
    auto parsed = std::from_chars(text.data() + 65, end, app);
    return parsed.ec == std::errc{} && parsed.ptr == end && app != 0;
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
    bool Running() const {
        std::lock_guard lock(mutex);
        return result == Result::Running;
    }
    void Finish(bool ok) {
        std::lock_guard lock(mutex);
        // Completion wins a late cancel after the installer committed its marker.
        result = ok ? Result::Installed : stop.load() ? Result::Stopped : Result::Failed;
    }
private:
    mutable std::mutex mutex;
    Progress progress;
    Result result = Result::Running;
};

template<class Progress> class BackgroundDownload {
    using Transfer = Job<Progress>;
    // current is owned by the UI thread. Each worker holds its own reference.
    mutable std::mutex mutex;
    std::shared_ptr<Transfer> current;
public:
    std::shared_ptr<Transfer> Current() const { std::lock_guard lock(mutex); return current; }
    bool Active(uint32_t app = 0) const {
        auto job = Current();
        return job && (!app || job->app == app) && job->Running();
    }
    template<class F>
    bool Start(uint32_t app, bool fast, Progress initial, F acquire) {
        std::lock_guard lock(mutex);
        if (!app || (current && current->Running())) return false;
        try {
            auto next = std::make_shared<Transfer>(app, fast, std::move(initial));
            std::thread([next, task=std::move(acquire)]() mutable {
                bool ok = false;
                try { ok = task(*next); } catch (...) {}
                next->Finish(ok);
            }).detach();
            current = std::move(next);
            return true;
        } catch (...) { return false; }
    }
};
} // namespace ghdownload
