#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>

namespace ghtrailer {
enum class Action { Start, Fullscreen, Toggle, Store };

inline Action Select(bool playing, bool failed, bool ended, bool fullscreen)
{
    if (failed) return Action::Store;
    if (!playing || ended) return Action::Start;
    return fullscreen ? Action::Toggle : Action::Fullscreen;
}

class Clock {
    static constexpr int64_t ticksPerSecond = 10000000; // Windows.Foundation.TimeSpan
    int64_t elapsed = -1, duration = -1;
    std::wstring label = L"--:-- / --:--";

    static std::wstring TwoDigits(int64_t value) {
        return (value < 10 ? L"0" : L"") + std::to_wstring(value);
    }
    static std::wstring Time(int64_t seconds) {
        if (seconds < 0) return L"--:--";
        if (seconds >= 3600)
            return std::to_wstring(seconds / 3600) + L":" + TwoDigits(seconds / 60 % 60) + L":" + TwoDigits(seconds % 60);
        return std::to_wstring(seconds / 60) + L":" + TwoDigits(seconds % 60);
    }
public:
    void Observe(int64_t positionTicks, int64_t durationTicks, bool ended)
    {
        const int64_t nextDuration = durationTicks > 0 && durationTicks != (std::numeric_limits<int64_t>::max)()
            ? durationTicks / ticksPerSecond : duration;
        int64_t nextElapsed = positionTicks >= 0 ? positionTicks / ticksPerSecond : elapsed;
        if (ended) nextElapsed = nextDuration >= 0 ? nextDuration : (std::max)(elapsed, nextElapsed);
        if (nextDuration >= 0) nextElapsed = (std::min)(nextElapsed, nextDuration);
        if (nextElapsed == elapsed && nextDuration == duration) return;
        elapsed = nextElapsed;
        duration = nextDuration;
        label = Time(elapsed) + L" / " + Time(duration);
    }
    const std::wstring& Label() const { return label; }
};
}
