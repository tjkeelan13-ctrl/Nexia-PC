// A process owns one game engine. Reopening Play can observe an unfinished
// authentication without dispatching another login into the same module.
#pragma once
#include "gh_session_outcome.h"
#include "../../corpus/shims/gh_cached_login_status.h"
#include <algorithm>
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
using ghcachedlogin::Stage;

enum class RetryAction { Observe, Launch, WaitForInstalls, Restart };

inline RetryAction Retry(Phase phase, bool requested, bool installing)
{
    if (phase == Phase::Ready) return RetryAction::Launch;
    if (!requested || (phase != Phase::Failed && phase != Phase::TimedOut)) return RetryAction::Observe;
    return installing ? RetryAction::WaitForInstalls : RetryAction::Restart;
}

inline bool OfferOffline(Phase phase, bool required, Stage stage) {
    return phase == Phase::Failed && !required && stage != Stage::AccountMismatch;
}

// These labels identify the last operation observed. A missing reply alone
// does not establish that Steam rejected the saved account.
inline ghsession::Reason FailureReason(Phase phase, Stage stage) {
    using ghsession::Reason;
    if (phase != Phase::Failed && phase != Phase::TimedOut) return Reason::None;
    switch (stage) {
    case Stage::LocalRecord: case Stage::LocalRecordChanged: return Reason::SteamLoginLocalRecord;
    case Stage::Disconnecting: case Stage::DisconnectTimeout: return Reason::SteamLoginDisconnect;
    case Stage::Connecting: case Stage::ConnectTimeout: return Reason::SteamLoginConnect;
    case Stage::Confirming: case Stage::ConfirmTimeout: return Reason::SteamLoginConfirmation;
    case Stage::AccountMismatch: return Reason::SteamLoginAccountMismatch;
    case Stage::Preparing: return Reason::SteamLoginServices;
    case Stage::StartingEngine: case Stage::EngineInit: return Reason::SteamLoginRuntime;
    default: return Reason::SteamLoginUnfinished;
    }
}

enum class RenewAction { Unavailable, WorkerRunning, TransfersRunning, Offer };

inline RenewAction AccountRenewal(Phase displayed, Phase worker, Stage stage, bool transfers, bool provider)
{
    if (!provider || FailureReason(displayed, stage) != ghsession::Reason::SteamLoginConfirmation)
        return RenewAction::Unavailable;
    if (Active(worker)) return RenewAction::WorkerRunning;
    if (worker != Phase::Failed) return RenewAction::Unavailable;
    return transfers ? RenewAction::TransfersRunning : RenewAction::Offer;
}

inline const wchar_t* FailureMessage(ghsession::Reason reason) {
    using ghsession::Reason;
    switch (reason) {
    case Reason::SteamLoginLocalRecord: return L"Steam could not read the saved sign-in on this console.";
    case Reason::SteamLoginDisconnect: return L"Steam did not close its temporary connection.";
    case Reason::SteamLoginConnect: return L"The game runtime could not reconnect to Steam.";
    case Reason::SteamLoginConfirmation: return L"Steam did not confirm the saved account in time.";
    case Reason::SteamLoginAccountMismatch: return L"Steam returned a different account. The game has been held.";
    case Reason::SteamLoginServices: return L"The account signed in, but game services did not finish starting.";
    case Reason::SteamLoginRuntime: return L"The Steam game runtime could not start its connection.";
    default: return L"The Steam game runtime did not complete sign-in.";
    }
}

class Attempt {
public:
    using Clock = std::chrono::steady_clock;
    std::atomic<bool> diagnosed{false}, validationRequested{false};
    std::atomic<Phase> phase{Phase::WaitingForTransfers};
    std::atomic<Stage> stage{static_cast<Stage>(0)};
    uint32_t app = 0;
    const Clock::time_point began = Clock::now();

    Phase Status() {
        Phase current = phase.load();
        if (current == Phase::WaitingForTransfers && Clock::now() >= queueUntil) {
            if (phase.compare_exchange_strong(current, Phase::Busy)) return Phase::Busy;
        }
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

    // The bridge reports stages without exposing a Steam ID or account data.
    // Give each blocking step a visible time limit without ever extending the
    // overall deadline. Repeating a progress callback cannot refresh the timer.
    void BridgeProgress(Stage next) {
        if (stage.exchange(next) == next) return;
        std::chrono::seconds budget{0};
        switch (next) {
        case Stage::StartingEngine: budget = std::chrono::seconds(70); break;
        case Stage::Reading: budget = std::chrono::seconds(35); break; // old bridges report stage 1 for all account work
        case Stage::Disconnecting: budget = std::chrono::seconds(10); break;
        case Stage::Connecting: budget = std::chrono::seconds(18); break;
        case Stage::Confirming: budget = std::chrono::seconds(25); break;
        case Stage::Preparing: budget = std::chrono::seconds(20); break;
        default: return; // a terminal detail is usable after the foreign call returns
        }
        const auto until = (Clock::now() + budget).time_since_epoch().count();
        deadline = (std::min)(overall, until);
        Progress(next == Stage::StartingEngine ? Phase::Connecting :
                 next == Stage::Preparing ? Phase::Preparing : Phase::SigningIn);
    }

    template<class Login>
    static std::shared_ptr<Attempt> Start(std::timed_mutex& metadata, Login login, uint32_t app = 0,
            std::chrono::milliseconds queueBudget = std::chrono::seconds(25),
            std::chrono::milliseconds loginBudget = std::chrono::seconds(100)) {
        auto attempt = std::make_shared<Attempt>();
        attempt->app = app;
        attempt->queueUntil = attempt->began + queueBudget;
        try {
            // Same-account CM users must wait until the actual authentication
            // call returns. The UI reads a separate deadline even if the provider hangs.
            std::thread([attempt, &metadata, login = std::move(login), loginBudget]() mutable {
                try {
                    std::unique_lock lease(metadata, std::defer_lock);
                    while (!lease.try_lock_for(std::chrono::milliseconds(20))) {
                        if (attempt->phase != Phase::WaitingForTransfers) return;
                        if (Clock::now() >= attempt->queueUntil) { attempt->Progress(Phase::Busy); return; }
                    }
                    if (Clock::now() >= attempt->queueUntil) { attempt->Progress(Phase::Busy); return; }
                    attempt->overall = (Clock::now() + loginBudget).time_since_epoch().count();
                    attempt->deadline = attempt->overall;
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
    Clock::time_point queueUntil{};
    Clock::rep overall = 0; // worker-only
    std::atomic<Clock::rep> deadline{0};
};
} // namespace ghsteamlogin
