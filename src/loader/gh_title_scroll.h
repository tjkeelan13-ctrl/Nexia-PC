// Scroll one continuous article in readable increments. Trailer focus stays
// distinct even when two actions fit on screen at the lower scroll limit.
#pragma once
#include "gh_ui_motion.h"
#include <algorithm>
#include <vector>

namespace ghtitle {
struct Stop { float offset; int trailer; };
struct Scroll {
    std::vector<Stop> stops;
    int index = 0;
    float from = 0.f, target = 0.f;
    uint64_t since = 0;
    float Offset(uint64_t now, bool animate) {
        const float wanted = Current().offset;
        if (!animate) { from = target = wanted; since = now; return wanted; }
        const float eased = ghuimotion::Ease(now >= since ? now - since : 0);
        const float current = from + (target - from) * eased;
        if (wanted != target) { from = current; target = wanted; since = now; }
        return current;
    }
    void Build(float height, float viewport, float firstTrailer, float stride, int count) {
        const float end = (std::max)(0.f, height - viewport);
        const float step = (std::max)(1.f, viewport * 0.58f);
        stops.clear();
        stops.push_back({0, -1});
        auto append = [&](float y, int trailer) {
            y = std::clamp(y, stops.back().offset, end);
            while (y - stops.back().offset > step + 1.f)
                stops.push_back({stops.back().offset + step, -1});
            if (trailer >= 0 || y > stops.back().offset + 1.f)
                stops.push_back({y, trailer});
        };
        for (int i = 0; i < count; ++i)
            append(firstTrailer + stride * i - (std::max)(0.f, (viewport - stride) * .35f), i);
        append(end, -1);
        index = std::clamp(index, 0, static_cast<int>(stops.size()) - 1);
    }
    void Move(int direction) {
        if (!stops.empty()) index = std::clamp(index + direction, 0, static_cast<int>(stops.size()) - 1);
    }
    Stop Current() const { return stops.empty() ? Stop{0, -1} : stops[index]; }
};
}
