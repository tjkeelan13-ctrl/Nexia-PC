#pragma once
#include "gh_background_download.h"
#include <algorithm>
#include <optional>
#include <cwchar>
#include <string>

namespace ghdownload {

// All counters come from the transfer. Rendering may catch up to a confirmed
// sample, but never estimates new work from the elapsed time or network rate.
struct ProgressFrame {
    double percent = 0;
    int files = 0, total = 0;
    Result state = Result::Queued;
    bool stopping = false;
};

inline int PercentHundredths(double percent)
{
    return static_cast<int>(std::clamp(percent, 0., 100.) * 100.);
}

inline std::wstring PercentLabel(int hundredths)
{
    const int whole = hundredths / 100, fraction = hundredths % 100;
    if (!fraction) return std::to_wstring(whole) + L"%";
    wchar_t text[12]{};
    std::swprintf(text, 12, L"%d.%02d%%", whole, fraction);
    return text;
}

// Keep the provider's existing 0–2% setup and 99–100% commit stages. For a
// known payload plan use absolute verified content bytes across all depots.
inline double PayloadPercent(int reported, std::optional<uint64_t> plannedBytes, uint64_t confirmedBytes,
                             int files, int totalFiles)
{
    if (!plannedBytes) return std::clamp(reported, 0, 99);
    if (*plannedBytes)
        return 2.0 + 97.0 * static_cast<double>((std::min)(confirmedBytes, *plannedBytes)) /
                            static_cast<double>(*plannedBytes);
    // A manifest containing only zero-byte files still has measurable work.
    if (totalFiles > 0) return 2.0 + 97.0 * std::clamp(files, 0, totalFiles) / totalFiles;
    return 2.0;
}

class ProgressDisplay {
    struct Counter {
        double from = 0, target = 0, durationMs = 150;
        uint64_t since = 0;
        bool haveChange = false;
        double At(uint64_t now) const {
            if (now < since || now - since >= durationMs) return target;
            return from + (target - from) * double(now - since) / durationMs;
        }
        double Show(double value, uint64_t now, bool snap, bool countFiles = false) {
            if (snap || value < target || now < since) {
                from = target = value;
                since = now;
                durationMs = 150;
                haveChange = false;
            } else if (value != target) {
                from = At(now);
                if (haveChange) {
                    // Use the spacing between new confirmed values; duplicate
                    // render frames and transfer heartbeats are not new data.
                    const double interval = std::clamp(double(now - since), 64.0, 1200.0);
                    durationMs = .25 * durationMs + .75 * interval;
                }
                if (countFiles && value - from <= 1.0) from = value;
                target = value;
                since = now;
                haveChange = true;
            }
            return At(now);
        }
    } bar_, files_;
    int total_ = 0;
    uint64_t lastDraw_ = 0;
    bool visible_ = false;
public:
    ProgressFrame Draw(Result state, bool stopping, double percent, int files, int total,
                       uint64_t now, bool animate) {
        const bool queued = state == Result::Queued;
        stopping = stopping && (state == Result::Running || queued);
        const bool snap = !animate || stopping || state != Result::Running || !visible_ ||
                          now < lastDraw_ || now - lastDraw_ > 350;
        // The final file may be ready while the installer is still committing its marker.
        percent = queued ? 0 : state == Result::Installed ? 100 : std::clamp(percent, 0.0, 99.0);
        total = queued ? 0 : (std::max)(0, total);
        files = std::clamp(files, 0, total);
        const double shown = bar_.Show(percent, now, snap);
        const int counted = static_cast<int>(files_.Show(files, now, snap || total_ != total, true));
        total_ = total;
        lastDraw_ = now;
        visible_ = true;
        return {shown, counted, total, state, stopping};
    }
};
} // namespace ghdownload
