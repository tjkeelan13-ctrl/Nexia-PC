// The baked panel and its input use the same visible row indices.
#pragma once

namespace ghguide {

enum class Item { Remap, Input, Friends, Downloads, Quit };
struct Menu {
    Item rows[5]{};
    int count = 0;

    constexpr Menu(bool friends, bool downloads)
    {
        rows[count++] = Item::Remap;
        rows[count++] = Item::Input;
        if (friends) rows[count++] = Item::Friends;
        if (downloads) rows[count++] = Item::Downloads;
        rows[count++] = Item::Quit;
    }

    constexpr int Top(int index) const { return 140 + (count == 5 ? 62 : 68) * index; }
    constexpr int Height() const { return count == 5 ? 58 : 64; }
};

inline constexpr bool HasDownloads =
#ifdef GH_PACKAGED_STEAM_LIBRARY
    true;
#else
    false;
#endif

constexpr int StepInputTab(int current, int direction)
{
    return (current + direction + 3) % 3;
}
} // namespace ghguide
