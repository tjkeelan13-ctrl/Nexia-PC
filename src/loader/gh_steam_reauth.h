// A provider can reject the current saved login from a download or library
// worker. Only the UI thread consumes that event and presents the QR screen.
#pragma once
#include <atomic>
#include <cstdint>
#include <utility>

namespace ghsteamlib {
struct Reauthentication {
    static constexpr uint64_t CheckIntervalMs = 15 * 60 * 1000;
    std::atomic<uint64_t> rejected{0};
    std::atomic<bool> required{false};
    bool prompt = false;
    uint64_t nextCheck = 0;

    void Schedule(uint64_t now) { nextCheck = now + CheckIntervalMs; }
    bool Due(uint64_t now) const { return nextCheck && now >= nextCheck; }
    void Report(unsigned generation) { rejected.store(uint64_t(generation) + 1); }
    bool Rejected(unsigned generation) const { return rejected.load() == uint64_t(generation) + 1; }
    bool Blocked(unsigned generation) const { return required.load() || Rejected(generation); }
    bool Require() {
        if (required.exchange(true)) return false;
        prompt = true;
        nextCheck = 0;
        return true;
    }
    bool TakePrompt(bool busy) {
        return !busy && std::exchange(prompt, false);
    }
    void Clear() { required = false; prompt = false; nextCheck = 0; }
};
}
