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

inline constexpr int64_t ticksPerSecond = 10000000; // Windows.Foundation.TimeSpan

struct SeekWindow {
    int64_t first = 0, last = 0;
    bool Valid() const {
        return first >= 0 && last > first && last != (std::numeric_limits<int64_t>::max)();
    }
};

// An adaptive source can expose several playable ranges. An empty range
// list on a finite file means the full timeline is available.
template<class Ranges>
inline SeekWindow WindowAt(const Ranges& ranges, int64_t position, int64_t duration)
{
    bool hasRanges = false;
    for (const auto& range : ranges) {
        hasRanges = true;
        SeekWindow window{range.Start.count(), range.End.count()};
        if (window.Valid() && position >= window.first && position <= window.last) return window;
    }
    return hasRanges ? SeekWindow{} : SeekWindow{0, duration};
}

// Position is the only session property changed by a skip. In particular, a
// paused trailer must stay paused even if fetching the target frame takes time.
template<class Session>
inline void Skip(Session& session, SeekWindow window, int64_t position, int direction)
{
    if (!window.Valid() || position < window.first || position > window.last || !direction) return;
    constexpr int64_t step = 10 * ticksPerSecond;
    const int64_t target = direction < 0
        ? position - (std::min)(step, position - window.first)
        : position + (std::min)(step, window.last - position);
    if (target != position) session.Position(decltype(session.Position()){target});
}

class Clock {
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
