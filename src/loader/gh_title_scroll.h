// Scroll one continuous article in readable increments. Trailer focus stays
// distinct even when two actions fit on screen at the lower scroll limit.
#pragma once
#include "gh_ui_motion.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace ghtitle {
struct Stop { float offset; int trailer; };
struct Scroll {
    std::vector<Stop> stops;
    int index = 0, aboutIndex = 0, reviewIndex = 0;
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
    void Build(float height, float viewport, float firstTrailer, float stride, int count,
               float about = -1.f, float reviews = -1.f) {
        const float end = (std::max)(0.f, height - viewport);
        const float step = (std::max)(1.f, viewport * 0.58f);
        stops.clear();
        stops.push_back({0, -1});
        auto append = [&](float y, int trailer) {
            y = std::clamp(y, stops.back().offset, end);
            const float start = stops.back().offset;
            const int segments = static_cast<int>(std::ceil((y - start) / step));
            for (int part = 1; part < segments; ++part)
                stops.push_back({start + (y - start) * part / segments, -1});
            if (trailer >= 0 || y > stops.back().offset + 1.f)
                stops.push_back({y, trailer});
        };
        // Land just above section headings. Inside a long section, distribute
        // the scroll increments evenly so a tiny last move cannot look stuck.
        if (about >= 0) append(about - .05f * viewport, -1);
        aboutIndex = static_cast<int>(stops.size()) - 1;
        if (reviews >= 0) append(reviews - .05f * viewport, -1);
        reviewIndex = static_cast<int>(stops.size()) - 1;
        for (int i = 0; i < count; ++i)
            append(firstTrailer + stride * i - (std::max)(0.f, (viewport - stride) * .35f), i);
        append(end, -1);
        index = std::clamp(index, 0, static_cast<int>(stops.size()) - 1);
    }
    void Move(int direction) {
        if (!stops.empty()) index = std::clamp(index + direction, 0, static_cast<int>(stops.size()) - 1);
    }
    void Section(int direction) {
        if (!direction || stops.empty()) return;
        // Headings may coincide on short or still-loading pages.
        int media = -1;
        for (int i = 0; i < static_cast<int>(stops.size()); ++i)
            if (stops[i].trailer >= 0) { media = i; break; }
        const int sections[]{0, aboutIndex, reviewIndex, media};
        int target = direction > 0 ? -1 : 0;
        for (int section : sections) {
            if (direction > 0 && section > index && (target < 0 || section < target)) target = section;
            if (direction < 0 && section < index && section > target) target = section;
        }
        if (target >= 0) index = target;
    }
    Stop Current() const { return stops.empty() ? Stop{0, -1} : stops[index]; }
};
}
