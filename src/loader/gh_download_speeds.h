#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <string>

namespace ghdownload {

struct Counters {
    uint64_t elapsedMs = 0, networkBytes = 0, diskReadBytes = 0, diskWriteBytes = 0;
};

struct Speeds {
    bool ready = false;
    double downloadMbps = 0, readMBps = 0, writeMBps = 0;
};

// A fresh depot transfer verifies chunks in memory and can legitimately perform
// no payload reads. Keep brief or tiny verify/resume reads visible in their own units.
inline std::wstring DiskRate(double mbPerSecond)
{
    if (mbPerSecond <= 0) return L"Idle";
    wchar_t text[40]{};
    if (mbPerSecond < .001) std::swprintf(text, 40, L"%.0f B/s", mbPerSecond * 1e6);
    else if (mbPerSecond < 1) std::swprintf(text, 40, L"%.1f kB/s", mbPerSecond * 1e3);
    else std::swprintf(text, 40, L"%.1f MB/s", mbPerSecond);
    return text;
}

inline std::wstring Amount(uint64_t bytes)
{
    wchar_t text[40]{};
    if (bytes < 1000) std::swprintf(text, 40, L"%u B", static_cast<unsigned>(bytes));
    else if (bytes < 1000000) std::swprintf(text, 40, L"%.1f kB", bytes / 1e3);
    else if (bytes < 1000000000) std::swprintf(text, 40, L"%.1f MB", bytes / 1e6);
    else std::swprintf(text, 40, L"%.2f GB", bytes / 1e9);
    return text;
}

// Round up so freeing the displayed amount covers the last measured deficit.
inline std::wstring SpaceHint(uint64_t bytes)
{
    if (!bytes) return L"Storage full. Free space on the games drive and retry.";
    if (bytes < 1000) return L"Free " + std::to_wstring(bytes) + L" B to resume";
    uint64_t unit = 1000;
    const wchar_t* label = L" kB";
    if (bytes >= 1000000000) { unit = 1000000000; label = L" GB"; }
    else if (bytes >= 1000000) { unit = 1000000; label = L" MB"; }
    const uint64_t step = unit / 10;
    const uint64_t tenths = bytes / step + (bytes % step != 0);
    return L"Free " + std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10) + label + L" to resume";
}

class SpeedMeter {
public:
    void Update(Counters now)
    {
        if (!count_ || now.elapsedMs < latest_.elapsedMs || now.networkBytes < latest_.networkBytes ||
            now.diskReadBytes < latest_.diskReadBytes || now.diskWriteBytes < latest_.diskWriteBytes) {
            samples_[0] = latest_ = now;
            count_ = 1;
            speeds_ = {};
            return;
        }
        latest_ = now;
        if (now.elapsedMs - samples_[count_ - 1].elapsedMs < sampleMs) return;

        // Keep the sample at the start of the window, or the last one preceding
        // it when callbacks are sparse. A long gap therefore uses measured time.
        std::size_t first = 0;
        while (first + 1 < count_ && now.elapsedMs - samples_[first + 1].elapsedMs >= windowMs)
            ++first;
        if (first) {
            for (std::size_t i = first; i < count_; ++i) samples_[i - first] = samples_[i];
            count_ -= first;
        }
        const auto& base = samples_[0];
        const double divisor = 1000.0 * (now.elapsedMs - base.elapsedMs); // bytes -> decimal MB/s
        speeds_ = {true, 8.0 * (now.networkBytes - base.networkBytes) / divisor,
                   (now.diskReadBytes - base.diskReadBytes) / divisor,
                   (now.diskWriteBytes - base.diskWriteBytes) / divisor};
        samples_[count_++] = now;
    }

    Speeds RatesAfterQuiet(uint64_t quietMs) const
    {
        if (!count_ || quietMs < sampleMs) return speeds_;
        if (quietMs >= windowMs) return {true, 0, 0, 0};
        auto meter = *this;
        auto totals = latest_;
        totals.elapsedMs += quietMs;
        meter.Update(totals);
        return meter.Rates();
    }

    const Counters& Latest() const { return latest_; }
    const Speeds& Rates() const { return speeds_; }

private:
    static constexpr uint64_t sampleMs = 500, windowMs = 2000;
    std::array<Counters, windowMs / sampleMs + 1> samples_{};
    std::size_t count_ = 0;
    Counters latest_{};
    Speeds speeds_{};
};

} // namespace ghdownload
