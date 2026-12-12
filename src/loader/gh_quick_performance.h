// Measurements shared by the experimental guide and the download scheduler.
#pragma once
#include "gh_presentation.h"

namespace ghquick {
struct Measurement {
    std::optional<ghpresentation::FrameStatistics> cadence;
    std::array<std::uint64_t, 60> historyUs{}; // oldest to newest, empty samples left-padded
    bool uneven{};
};

inline Measurement Measure(const ghpresentation::FrameCadence& frames, std::uint64_t nowUs)
{
    Measurement out;
    if (!frames.LastUs() || nowUs < frames.LastUs() || nowUs - frames.LastUs() > 1'500'000)
        return out;
    out.cadence = frames.Statistics();
    if (!out.cadence) return out;
    for (std::size_t age = 0; age < out.historyUs.size(); ++age)
        out.historyUs[out.historyUs.size() - 1 - age] = frames.RecentInterval(age);
    // A regular 30 FPS cap has an even frame cadence. Slow background work only
    // when a substantial tail of the current window is actually missing that pace.
    const auto& s = *out.cadence;
    out.uneven = s.intervals >= 16 && s.p95IntervalUs >= 20'000 &&
        double(s.p95IntervalUs) >= 1.4 * double(s.medianIntervalUs);
    return out;
}
}
