// A filtered library row's position can change when an install finishes or an
// external source refreshes. Keep the executable as well as the Steam app ID:
// a single game may expose several launch targets.
#pragma once
#include "gh_universal_input.h"
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <cstdlib>
#include <string>
#include <string_view>

namespace ghlibrary {
inline bool SameGuest(std::wstring_view a, std::wstring_view b)
{
    if (a.size() != b.size()) return false;
    auto fold = [](wchar_t c) { return c == L'/' ? std::wint_t(L'\\') : std::towlower(c); };
    return std::equal(a.begin(), a.end(), b.begin(), [&](wchar_t x, wchar_t y) { return fold(x) == fold(y); });
}

struct Focus {
    uint32_t app = 0;
    std::wstring guest;
    int index = 0;

    template<class Rows> static Focus Capture(const Rows& rows, int selected)
    {
        if (selected < 0 || selected >= int(rows.size())) return {};
        return {rows[selected].app, rows[selected].guest, selected};
    }
    template<class Rows> int Find(const Rows& rows) const
    {
        int sameApp = -1;
        for (int i = 0; i < int(rows.size()); ++i) {
            const auto& row = rows[i];
            if (app && row.app != app) continue;
            if (!guest.empty() && SameGuest(row.guest, guest)) return i;
            if (app && (sameApp < 0 || std::abs(i-index) < std::abs(sameApp-index))) sameApp = i;
        }
        return sameApp;
    }
    template<class Rows> int Neighbour(const Rows& rows) const
    {
        return rows.empty() ? 0 : std::clamp(index, 0, int(rows.size())-1);
    }
};

// The OSK is also used by tools beneath a game page. Its working text can
// change while this snapshot retains the library search and drawer.
struct PageOrigin {
    Focus game;
    int drawer = 0;
    std::wstring query;
    bool home = false;

    template<class Rows> static PageOrigin Open(const Rows& rows, int selected, int drawer,
                                                 const std::wstring& query, bool home) {
        return {Focus::Capture(rows,selected),drawer,query,home};
    }
    template<class Rows, class Filter> int Return(Rows& rows, int& activeDrawer, std::wstring& activeQuery,
                                                  Filter applyFilter) const {
        activeDrawer = drawer;
        activeQuery = query;
        applyFilter();
        const int exact = game.Find(rows);
        return exact >= 0 ? exact : game.Neighbour(rows);
    }
};

// Consume only the controls held during a page transition. Other controls,
// including a stick moved in the opposite direction, remain immediately usable.
class ReleaseHeld {
    uint16_t buttons = 0;
    int stickX = 0, stickY = 0;
    static int Direction(int16_t v) { return (v > 16000) - (v < -16000); }
public:
    void Capture(ghinput::PadSample pad) {
        buttons = pad.buttons;
        stickX = Direction(pad.leftX);
        stickY = Direction(pad.leftY);
    }
    ghinput::PadSample Read(ghinput::PadSample pad) {
        if (!pad.connected) { Capture({}); return {}; }
        buttons &= pad.buttons;
        pad.buttons &= ~buttons;
        if (stickX && Direction(pad.leftX)==stickX) pad.leftX = 0;
        else stickX = 0;
        if (stickY && Direction(pad.leftY)==stickY) pad.leftY = 0;
        else stickY = 0;
        return pad;
    }
};
}
