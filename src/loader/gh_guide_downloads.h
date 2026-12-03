// Only games the signed-in library reported can enter the in-game install list.
#pragma once
#include <algorithm>
#include <cstdint>


namespace ghguidedl {

inline constexpr int Visible = 4;

inline bool Eligible(uint32_t app, uint32_t playing, bool owned, bool acquire,
                     bool incomplete, bool hasProvider, bool custom)
{
    return app && app != playing && owned && (acquire || incomplete) && hasProvider && !custom;
}

struct Cursor {
    int selected = 0;
    int first = 0;

    // Preserve selection when an earlier download finishes. If the pressed
    // title has just disappeared, the new neighbour must wait for a fresh A.
    bool Removing(int index)
    {
        const bool removedFocus = index == selected;
        if (index < selected) --selected;
        return removedFocus;
    }

    void Move(int delta, int count)
    {
        selected = std::clamp(selected + delta, 0, (std::max)(0, count - 1));
        first = std::clamp(first, (std::max)(0, selected - Visible + 1),
                           (std::min)(selected, (std::max)(0, count - Visible)));
    }
};

} // namespace ghguidedl
