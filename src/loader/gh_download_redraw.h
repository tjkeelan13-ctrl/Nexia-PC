#pragma once
#include <cstdint>

// Timestamps are monotonic UI-thread milliseconds. Every acquisition owns a fresh clock.
struct GhDownloadRedraw {
    std::uint64_t last = 0;
    bool presented = false;

    bool Due(std::uint64_t now, bool transition)
    {
        if (presented && !transition && now - last < 200) return false;
        presented = true;
        last = now;
        return true;
    }
};
