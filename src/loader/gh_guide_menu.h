// The baked panel and its input use the same visible row indices.
#pragma once

#include <algorithm>

#if defined(GH_NEXIA_CONSOLE_THEME) && defined(GH_PACKAGED_STEAM_LIBRARY)
#define GH_NEXIA_QUICK_GUIDE 1
#endif

namespace ghguide {

inline constexpr bool HasQuick =
#ifdef GH_NEXIA_QUICK_GUIDE
    true;
#else
    false;
#endif

enum class Item { GameControls, Input, Quick, Friends, Downloads, Quit };
struct Menu {
    Item rows[6]{};
    int count = 0;

    constexpr Menu(bool friends, bool downloads, bool quick = HasQuick)
    {
        rows[count++] = Item::GameControls;
        if (quick) rows[count++] = Item::Quick;
        rows[count++] = Item::Input;
        if (friends) rows[count++] = Item::Friends;
        if (downloads) rows[count++] = Item::Downloads;
        rows[count++] = Item::Quit;
    }

    constexpr int Top(int index) const { return 140 + (count == 6 ? 51 : count == 5 ? 62 : 68) * index; }
    constexpr int Height() const { return count == 6 ? 48 : count == 5 ? 58 : 64; }
};

// Three temporary game modes followed by the existing saved-profile switch.
inline constexpr int RemapRow = 3;
inline constexpr int PreparingControls = 8;

constexpr int MoveControlRow(int row, bool up, bool down)
{
    return std::clamp(row + int(down) - int(up), 0, RemapRow);
}

enum class ControlAction { None, Back, ApplyMode, ToggleRemap };

constexpr ControlAction ChooseControl(int row, bool select, bool back, bool ready)
{
    if (back) return ControlAction::Back;
    if (!select || !ready) return ControlAction::None;
    return row == RemapRow ? ControlAction::ToggleRemap : ControlAction::ApplyMode;
}

constexpr int ControlArt(int row, int activeMode, bool remap)
{
    if (row == RemapRow) return 6 + int(remap);
    return row + (row == activeMode ? 3 : 0);
}

inline constexpr const wchar_t* ControlLabels[] = {
    L"Game profile", L"Menu focus", L"Virtual pointer",
    L"Game profile   ·   Active", L"Menu focus   ·   Active", L"Virtual pointer   ·   Active",
    L"Game profile remapping   ·   Off", L"Game profile remapping   ·   On",
    L"Preparing game controls…"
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
