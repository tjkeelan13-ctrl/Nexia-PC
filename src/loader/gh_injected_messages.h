// Filtering policy for the synthetic main window queue. The caller owns the
// thread and locking rules and supplies Win32 message ids.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace ghinjected {

struct Filter {
    uintptr_t window;
    uintptr_t mainWindow;
    uint32_t first;
    uint32_t last;

    bool Matches(uint32_t message) const
    {
        return (!window || window == mainWindow) &&
               ((!first && !last) || (message >= first && message <= last));
    }
};

template <std::size_t N>
class ActivationBurst {
    static_assert(N > 0 && N < 32);
    static constexpr uint32_t all = (uint32_t{1} << N) - 1;
    uint32_t pending_ = all;

public:
    bool Untouched() const { return pending_ == all; }
    bool Pending() const { return pending_ != 0; }
    void Reset() { pending_ = all; }
    void Hold() { pending_ = 0; }

    std::optional<std::size_t> Read(const uint32_t (&messages)[N], const Filter& filter,
                                    bool remove, bool scan)
    {
        for (std::size_t i = 0; i < N; ++i) {
            const uint32_t bit = uint32_t{1} << i;
            if (!(pending_ & bit)) continue;
            if (filter.Matches(messages[i])) {
                if (remove) pending_ &= ~bit;
                return i;
            }
            if (!scan) break;
        }
        return std::nullopt;
    }
};

template <class Queue, class Message>
bool ReadQueued(Queue& queue, Message& out, const Filter& filter, bool remove, bool scan)
{
    auto item = queue.begin();
    if (scan) {
        item = std::find_if(item, queue.end(), [&](const auto& candidate) {
            return filter.Matches(candidate.message);
        });
    }
    if (item == queue.end() || !filter.Matches(item->message)) return false;
    out = *item;
    if (remove) {
        if (item == queue.begin()) queue.pop_front();
        else queue.erase(item);
    }
    return true;
}

} // namespace ghinjected
