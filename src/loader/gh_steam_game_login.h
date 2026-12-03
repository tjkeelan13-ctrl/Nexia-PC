// A process owns one game engine. Reopening Play can observe an unfinished
// authentication without dispatching another login into the same module.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

namespace ghsteamlogin {
enum class Phase { WaitingForTransfers, Connecting, SigningIn, Preparing, Ready, Failed, TimedOut, Busy, UpdateBridge, Cancelled };
inline bool Active(Phase p) {
    return p == Phase::WaitingForTransfers || p == Phase::Connecting || p == Phase::SigningIn || p == Phase::Preparing;
}
class Attempt {
public:
    using Clock = std::chrono::steady_clock;
    std::atomic<bool> diagnosed{false};
    std::atomic<Phase> phase{Phase::WaitingForTransfers};
    const Clock::time_point began = Clock::now();

    Phase Status() const {
        Phase current = phase.load();
        const auto expiry = deadline.load();
        if (current != Phase::WaitingForTransfers && Active(current) && expiry && Clock::now().time_since_epoch().count() >= expiry)
            return Phase::TimedOut;
        return current;
    }
    void CancelIfQueued() {
        Phase waiting = Phase::WaitingForTransfers;
        phase.compare_exchange_strong(waiting, Phase::Cancelled);
    }
    void Progress(Phase next) {
        Phase prev = phase.load();
        while (Active(prev) && !phase.compare_exchange_weak(prev, next)) {}
    }

    template<class Login>
    static std::shared_ptr<Attempt> Start(std::timed_mutex& metadata, Login login,
            std::chrono::milliseconds queueBudget = std::chrono::seconds(25),
            std::chrono::milliseconds loginBudget = std::chrono::seconds(90)) {
        auto attempt = std::make_shared<Attempt>();
        try {
            // Same-account CM users must wait until the actual authentication
            // call returns. The UI reads a separate deadline even if the provider hangs.
            std::thread([attempt, &metadata, login = std::move(login), queueBudget, loginBudget]() mutable {
                try {
                    const auto queueDeadline = attempt->began + queueBudget;
                    std::unique_lock lease(metadata, std::defer_lock);
                    while (!lease.try_lock_for(std::chrono::milliseconds(20))) {
                        if (attempt->phase != Phase::WaitingForTransfers) return;
                        if (Clock::now() >= queueDeadline) { attempt->Progress(Phase::Busy); return; }
                    }
                    attempt->deadline = (Clock::now() + loginBudget).time_since_epoch().count();
                    Phase waiting = Phase::WaitingForTransfers;
                    if (!attempt->phase.compare_exchange_strong(waiting, Phase::Connecting)) return;
                    const Phase result = login(*attempt);
                    lease.unlock();
                    attempt->phase = result;
                } catch (...) { attempt->Progress(Phase::Failed); }
            }).detach();
        } catch (...) { attempt->phase = Phase::Failed; }
        return attempt;
    }
private:
    std::atomic<Clock::rep> deadline{0};
};
} // namespace ghsteamlogin
