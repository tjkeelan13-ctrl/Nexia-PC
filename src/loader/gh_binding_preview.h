// Artwork and store descriptions follow the current account's library row.
// Local files with matching names are independent of catalog games.
#pragma once
#include <cstdint>

namespace ghbinding {
struct PreviewSource {
    uint32_t app = 0;
    unsigned account = 0;
    uint64_t readyAt = 0, nextLookup = 0;

    bool Select(uint32_t id, bool custom, bool owned, unsigned session, uint64_t now)
    {
        const uint32_t next = !custom && owned ? id : 0;
        if (app == next && account == session) return false;
        app = next;
        account = session;
        // D-pad repeats arrive faster than this. Scrolling past a title should
        // not enqueue its art and two store requests before the player lands.
        readyAt = nextLookup = now + 180;
        return true;
    }

    uint32_t Art(uint64_t now) const { return now >= readyAt ? app : 0; }

    bool Poll(uint64_t now)
    {
        if (!app || now < nextLookup) return false;
        nextLookup = now + 250;
        return true;
    }
};
} // namespace ghbinding
