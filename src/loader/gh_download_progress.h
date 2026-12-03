#pragma once
#include "gh_background_download.h"
#include <algorithm>

namespace ghdownload {

// All counters come from the transfer. Rendering may catch up to a confirmed
// sample, but never estimates new work from the elapsed time or network rate.
struct ProgressFrame {
    double percent = 0;
    int files = 0, total = 0;
    Result state = Result::Queued;
    bool stopping = false;
};

class ProgressDisplay {
    struct Counter {
        double from = 0;
        int target = 0;
        uint64_t since = 0;
        double At(uint64_t now) const {
            constexpr uint64_t durationMs = 150;
            if (now < since || now - since >= durationMs) return target;
            return from + (target - from) * double(now - since) / durationMs;
        }
        double Show(int value, uint64_t now, bool snap) {
            if (snap || value < target || now < since) {
                from = target = value;
                since = now;
            } else if (value != target) {
                from = At(now);
                target = value;
                since = now;
            }
            return At(now);
        }
    } bar_, files_;
    int total_ = 0;
    uint64_t lastDraw_ = 0;
    bool visible_ = false;
public:
    ProgressFrame Draw(Result state, bool stopping, int percent, int files, int total,
                       uint64_t now, bool animate) {
        const bool queued = state == Result::Queued;
        stopping = stopping && (state == Result::Running || queued);
        const bool snap = !animate || stopping || state != Result::Running || !visible_ ||
                          now < lastDraw_ || now - lastDraw_ > 350;
        // The final file may be ready while the installer is still committing its marker.
        percent = queued ? 0 : state == Result::Installed ? 100 : std::clamp(percent, 0, 99);
        total = queued ? 0 : (std::max)(0, total);
        files = std::clamp(files, 0, total);
        const double shown = bar_.Show(percent, now, snap);
        const int counted = static_cast<int>(files_.Show(files, now, snap || total_ != total));
        total_ = total;
        lastDraw_ = now;
        visible_ = true;
        return {shown, counted, total, state, stopping};
    }
};
} // namespace ghdownload
