#pragma once

#include "gh_ui.h"
#include "gh_guide_menu.h"

// Paint-only guide UI, shared by the pre-guest texture bake and the WIC preview.
// Its fixed pixel coordinates match the texture copies in OverlayBlit.
inline constexpr float kOvlW = 920.f, kOvlH = 540.f;
inline constexpr float kOvlPad = 28.f, kOvlSubY = 96.f, kOvlFootY = 64.f;
inline constexpr float kOvlRowH = 56.f, kOvlRowX = kOvlPad, kOvlRowY0 = 148.f;
inline constexpr UINT kOvlRowW = 864, kOvlRowPh = 52;

inline bool GhUiGuideNexia()
{
    return std::strcmp(GhThemeCurrent().layout, "nexia-console") == 0;
}

inline void GhUiGuideChrome(const wchar_t* nexiaSection = L"Game guide")
{
    const auto title = D2D1::RectF(36.f, 16.f, kOvlW - 36.f, 96.f);
    if (GhUiGuideNexia()) {
        const auto head = D2D1::RectF(0.f, 0.f, kOvlW, 87.f);
        GhUiTaperedFill(D2D1::RectF(0.f, 0.f, 634.f, head.bottom), GH_ROLE_PANEL_ALT, 42.f);
        GhUiTaperedFill(D2D1::RectF(0.f, 0.f, 314.f, 5.f), GH_ROLE_ACCENT, 6.f);
        GhUiFill(D2D1::RectF(0.f, head.bottom, kOvlW, head.bottom + 1.f), GH_ROLE_EDGE, 0.f);
        GhUiStroke(GhUiInset(D2D1::RectF(0.f, 0.f, kOvlW, kOvlH), 0.5f, 0.5f), GH_ROLE_EDGE, 0.f, 1.f);
        GhUiTextDraw(L"Nexia PC", GH_TYPE_TITLE, D2D1::RectF(36.f, 3.f, 610.f, head.bottom), GH_ROLE_TEXT);
        GhUiTextDraw(nexiaSection, GH_TYPE_SMALL,
                     D2D1::RectF(646.f, 8.f, kOvlW - 36.f, head.bottom), GH_ROLE_TEXT_DIM,
                     DWRITE_TEXT_ALIGNMENT_TRAILING);
        return;
    }
    constexpr float edge = 3.f;
    GhUiFill(D2D1::RectF(0, 0, kOvlW, 6.f), GH_ROLE_ACCENT, 0.f);
    GhUiFill(D2D1::RectF(0, 0, edge, kOvlH), GH_ROLE_ACCENT, 0.f);
    GhUiFill(D2D1::RectF(kOvlW - edge, 0, kOvlW, kOvlH), GH_ROLE_ACCENT, 0.f);
    GhUiFill(D2D1::RectF(0, kOvlH - edge, kOvlW, kOvlH), GH_ROLE_ACCENT, 0.f);
    GhUiTextDraw(GH_PRODUCT_HEADING, GH_TYPE_TITLE, title, GH_ROLE_TEXT);
}

inline void GhUiGuideSub(const wchar_t* text)
{
    GhUiTextDraw(text, GH_TYPE_SMALL,
                 D2D1::RectF(40.f, kOvlSubY, kOvlW - 40.f, kOvlSubY + 40.f), GH_ROLE_TEXT_DIM);
}

inline void GhUiGuideHints(const GhUiHint* hints, int count, float footY = kOvlFootY)
{
    auto bar = D2D1::RectF(40.f, kOvlH - footY, kOvlW - 40.f, kOvlH - 20.f);
    int first = count;
    if (GhUiGuideNexia()) {
        if (count > 1 && GhUiHintsWidth(hints, count) > GhUiW(bar)) {
            first = (count + 1) / 2;
            bar.top = kOvlH - 101.f;
            bar.bottom = kOvlH - 55.f;
        }
        GhUiFill(D2D1::RectF(1.f, bar.top - 5.f, kOvlW - 1.f, kOvlH - 1.f), GH_ROLE_PANEL_ALT, 0.f);
        GhUiFill(D2D1::RectF(1.f, bar.top - 5.f, kOvlW - 1.f, bar.top - 4.f), GH_ROLE_EDGE, 0.f);
    }
    GhUiHintBar(hints, first, bar, DWRITE_TEXT_ALIGNMENT_LEADING, GH_ROLE_TEXT_DIM);
    if (first < count) {
        bar.top = bar.bottom;
        bar.bottom = kOvlH - 9.f;
        GhUiHintBar(hints + first, count - first, bar, DWRITE_TEXT_ALIGNMENT_LEADING, GH_ROLE_TEXT_DIM);
    }
}

inline void GhUiGuideRow(float y, float h, bool on, const wchar_t* label,
                         const wchar_t* trail = nullptr, bool accentTrail = false)
{
    const auto box = D2D1::RectF(kOvlPad, y, kOvlW - kOvlPad, y + h);
    GhUiRowBg(box, on, GhUiGuideNexia());
    const float rightPad = !trail && GhUiGuideNexia() ? 20.f : 192.f;
    GhUiTextDraw(label, GH_TYPE_ITEM,
                 D2D1::RectF(box.left + 20.f, y, box.right - rightPad, y + h),
                 GhUiRowTextRole(on, GH_ROLE_TEXT_DIM));
    if (trail && *trail)
        GhUiTextDraw(trail, GH_TYPE_ITEM,
                     D2D1::RectF(box.right - 182.f, y, box.right - 20.f, y + h),
                     accentTrail ? GH_ROLE_ACCENT : GhUiRowTextRole(on, GH_ROLE_TEXT_DIM),
                     DWRITE_TEXT_ALIGNMENT_TRAILING);
}

inline int GhUiGuideTileRole(bool selected)
{
    return selected ? GH_ROLE_SELECTION : (GhUiGuideNexia() ? GH_ROLE_PANEL_ALT : GH_ROLE_PANEL);
}

// Dynamic tiles have separate WIC and GDI bakes. Both paint the same opaque
// focus strip before text so selected list rows match the static menu's blade.
inline constexpr int kOvlTileFocusW = 8;

inline void GhUiGuideTile(const D2D1_RECT_F& box, bool selected)
{
    GhUiFill(box, GhUiGuideTileRole(selected), 0.f);
    if (selected && GhUiGuideNexia())
        GhUiFill(D2D1::RectF(box.left, box.top, box.left + kOvlTileFocusW, box.bottom), GH_ROLE_ACCENT, 0.f);
}

inline void GhUiGuideButton(float top, float bottom, int fillRole, const wchar_t* label)
{
    const auto box = D2D1::RectF(kOvlPad, top, kOvlW - kOvlPad, bottom);
    int textRole = GH_ROLE_TEXT_ON_SEL;
    if (GhUiGuideNexia()) {
        GhUiTaperedFill(box, fillRole, 22.f);
        if (fillRole == GH_ROLE_SELECTION) GhUiBladeFocus(box);
        if (fillRole == GH_ROLE_WARN) textRole = GH_ROLE_BLACK;
    } else {
        GhUiFill(box, fillRole, GhThemeCurrent().radius);
    }
    GhUiTextDraw(label, GH_TYPE_ITEM, GhUiInset(box, 20.f, 0.f), textRole);
}

inline void GhUiGuideMenu(int selected, bool hasInvite, bool sequenceReport = false)
{
    GhUiGuideChrome();
    GhUiGuideSub(sequenceReport ? L"Y   Half-Life tram help and reports" : L"Menu + View to close");
    ghguide::Menu menu(hasInvite, ghguide::HasDownloads);
    for (int i = 0; i < menu.count; ++i) {
        const auto item = menu.rows[i];
        const wchar_t* label = L"";
        switch (item) {
        case ghguide::Item::GameControls: label = L"Game controls"; break;
        case ghguide::Item::Quick: label = L"Quick settings"; break;
        case ghguide::Item::Input: label = L"Input settings"; break;
        case ghguide::Item::Friends: label = L"Invite friends"; break;
        case ghguide::Item::Downloads: label = L"Downloads"; break;
        case ghguide::Item::Quit:
            label = GhUiGuideNexia() ? L"Return to Nexia PC" : L"Return to " GH_PRODUCT_NAME_W;
            break;
        }
        GhUiGuideRow(float(menu.Top(i)), float(menu.Height()), selected == i, label);
    }
    const GhUiHint hints[] = {
        { GH_GLYPH_A, L"Select" },
#ifdef GH_PACKAGED_STEAM_LIBRARY
        { GH_GLYPH_X, L"Downloads" },
#endif
        { GH_GLYPH_B, L"Close" }
    };
    GhUiGuideHints(hints, static_cast<int>(std::size(hints)));
}

inline void GhUiGuideSequenceChrome()
{
    GhUiGuideChrome(L"Tram help");
    GhUiGuideSub(L"Half-Life");
    GhUiTextDraw(L"Send privately while the game runs.",
        GH_TYPE_ITEM, D2D1::RectF(kOvlPad, 150.f, kOvlW-kOvlPad, 222.f), GH_ROLE_TEXT);
    GhUiTextDraw(L"Includes the build, map and navigation-file observations,",
        GH_TYPE_SMALL, D2D1::RectF(kOvlPad, 222.f, kOvlW-kOvlPad, 260.f), GH_ROLE_TEXT_DIM);
    GhUiTextDraw(L"and recent frame activity. Reports expire after three days.",
        GH_TYPE_SMALL, D2D1::RectF(kOvlPad, 260.f, kOvlW-kOvlPad, 298.f), GH_ROLE_TEXT_DIM);
    const GhUiHint hint[] = {{ GH_GLYPH_B, L"Back" }};
    GhUiGuideHints(hint, 1);
}

inline void GhUiGuideChapterChrome()
{
    GhUiGuideChrome(L"Tram help");
    GhUiGuideSub(L"Half-Life");
    GhUiTextDraw(L"Start Anomalous Materials?", GH_TYPE_ITEM,
        D2D1::RectF(kOvlPad, 150.f, kOvlW-kOvlPad, 218.f), GH_ROLE_TEXT);
    GhUiTextDraw(L"Nexia will restart Half-Life at the next chapter.", GH_TYPE_SMALL,
        D2D1::RectF(kOvlPad, 236.f, kOvlW-kOvlPad, 276.f), GH_ROLE_TEXT_DIM);
    GhUiTextDraw(L"Unsaved progress will be lost. Autosaves may change.", GH_TYPE_SMALL,
        D2D1::RectF(kOvlPad, 279.f, kOvlW-kOvlPad, 319.f), GH_ROLE_TEXT_DIM);
    GhUiTextDraw(L"Your manual saves stay available in Load Game.", GH_TYPE_SMALL,
        D2D1::RectF(kOvlPad, 322.f, kOvlW-kOvlPad, 362.f), GH_ROLE_TEXT_DIM);
    const GhUiHint hints[] = {{GH_GLYPH_A,L"Start chapter"},{GH_GLYPH_B,L"Cancel"}};
    GhUiGuideHints(hints, 2);
}

inline void GhUiGuideGameControlsChrome()
{
    GhUiGuideChrome(L"Game controls");
    GhUiGuideSub(L"Controller mode for this game");
    GhUiTextDraw(L"Menu focus uses arrow keys, Enter and Esc.", GH_TYPE_SMALL,
                 D2D1::RectF(40.f, 378.f, kOvlW - 40.f, 417.f), GH_ROLE_TEXT_DIM);
    GhUiTextDraw(L"Choose Game profile to resume gameplay.", GH_TYPE_SMALL,
                 D2D1::RectF(40.f, 417.f, kOvlW - 40.f, 456.f), GH_ROLE_TEXT_DIM);
    const GhUiHint hints[] = { { GH_GLYPH_A, L"Select" }, { GH_GLYPH_B, L"Back" } };
    GhUiGuideHints(hints, 2);
}

inline constexpr wchar_t kGuideDownloadsSub[] = L"Downloads  ·  owned games";
inline const GhUiHint kGuideDownloadHints[] = {
    { GH_GLYPH_A, L"Install" }, { GH_GLYPH_Y, L"Download this next" }, { GH_GLYPH_X, L"Stop" }, { GH_GLYPH_B, L"Back" },
};

inline void GhUiGuideInputHub(int selected, bool showRoster)
{
    GhUiGuideChrome();
    GhUiGuideSub(L"Controller input");
    constexpr float rowH = 72.f;
    GhUiGuideRow(148.f, rowH, selected == 0, L"Profiles");
    GhUiGuideRow(228.f, rowH, selected == 1, L"Layout");
    GhUiGuideRow(308.f, rowH, selected == 2, L"Sensitivity & options");
    if (showRoster) {
        const wchar_t* text = GhUiGuideNexia() ? L"Hold Menu. D-pad left assigns P1, right assigns P2."
            : L"Hold Menu and press D-pad left for Player 1 or right for Player 2.";
        GhUiTextDraw(text, GH_TYPE_SMALL, D2D1::RectF(40.f, 386.f, kOvlW - 40.f, 426.f), GH_ROLE_TEXT);
    }
    const GhUiHint hints[] = { { GH_GLYPH_A, L"Open" }, { GH_GLYPH_B, L"Back" } };
    GhUiGuideHints(hints, 2);
}

inline void GhUiGuideProfilesChrome()
{
    GhUiGuideChrome();
    GhUiGuideSub(L"Profiles  ·  LB / RB switches tabs");
    const GhUiHint hints[] = {
        { GH_GLYPH_A, L"Use" }, { GH_GLYPH_X, L"Rename" }, { GH_GLYPH_Y, L"Duplicate" },
        { GH_GLYPH_VIEW, L"Delete" }, { GH_GLYPH_B, L"Back" },
    };
    GhUiGuideHints(hints, int(std::size(hints)));
}

inline void GhUiGuideConfirm()
{
    GhUiGuideChrome();
    GhUiTextDraw(L"Leave this game?", GH_TYPE_ITEM,
                 D2D1::RectF(40.f, 160.f, kOvlW - 40.f, 230.f), GH_ROLE_TEXT);
    GhUiTextDraw(L"Unsaved progress in the title may be lost.", GH_TYPE_SMALL,
                 D2D1::RectF(40.f, 230.f, kOvlW - 40.f, 280.f), GH_ROLE_TEXT_DIM);
    GhUiGuideButton(310.f, 390.f, GH_ROLE_WARN, GhUiGuideNexia()
        ? L"A   Yes, return to Nexia PC" : L"A   Yes, return to " GH_PRODUCT_NAME_W);
    const GhUiHint hints[] = { { GH_GLYPH_B, L"Cancel" } };
    GhUiGuideHints(hints, 1);
}
