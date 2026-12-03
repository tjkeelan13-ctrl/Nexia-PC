// A WGI hotplug can invalidate a collection or one of its items between calls.
// Keep the poller alive and publish a fresh neutral sample until a read succeeds.
#pragma once

#include <algorithm>
#include <cstdint>

namespace ghinput {

class PadPollBackoff {
public:
    void Reset() { delayMs = 0; }

    bool Ready(uint64_t now) const { return now - failedAt >= delayMs; }

    bool RecordFailure(uint64_t now)
    {
        const bool first = delayMs == 0;
        failedAt = now;
        delayMs = first ? 250 : (std::min)(delayMs * 2, uint64_t{4000});
        return first;
    }

private:
    uint64_t failedAt = 0, delayMs = 0;
};

enum class PadPollResult { Connected, Empty, Unavailable };

template<class State, class Enumerate, class Read>
PadPollResult PollCurrentPad(State& output, Enumerate enumerate, Read read)
{
    output = {};
    unsigned count;
    try {
        count = (std::min)(static_cast<unsigned>(enumerate()), 4u);
    } catch (...) {
        return PadPollResult::Unavailable;
    }
    for (unsigned i = 0; i < count; ++i) {
        try {
            output = read(i);
            return PadPollResult::Connected;
        } catch (...) {
            // The first item may already be gone while a second pad is live.
        }
    }
    return count ? PadPollResult::Unavailable : PadPollResult::Empty;
}

} // namespace ghinput
