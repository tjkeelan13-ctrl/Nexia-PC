#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace ghdownload {

struct Counters {
    uint64_t elapsedMs = 0, networkBytes = 0, diskReadBytes = 0, diskWriteBytes = 0;
};

struct Speeds {
    bool ready = false;
    double downloadMbps = 0, readMBps = 0, writeMBps = 0;
};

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
