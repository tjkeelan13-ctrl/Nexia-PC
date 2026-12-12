// gh_ui_layout.h -- the layout interface, the registry, and the page entry points.
//
// THE DECISION THIS HEADER ENCODES
// --------------------------------
// Layouts are code; themes are data. A LAYOUT is a compiled renderer with a
// stable id -- "list", "blades", "grid" -- that ships inside the binary. A THEME
// is data that names a layout and supplies tokens. That is what lets a theme be
// downloaded from the package repository while containing nothing executable,
// and it is still enough for two themes to look nothing like each other,
// because the layout one of them selects is nothing like the other's.
//
// The price, paid knowingly: a genuinely NEW structure needs an app update. It
// costs the seven functions below, which is the reason the page archetypes were
// collapsed to seven in the first place.
#pragma once

#include "gh_ui.h"
#include "gh_ui_vm.h"

// ---------------------------------------------------------------------------
// The interface a layout implements
// ---------------------------------------------------------------------------
// `chrome` draws the header, the footer and anything else that frames a page,
// and RETURNS the rectangle left over for the body. Every other entry point is
// handed that rectangle, so a layout that wants a sidebar, a blade strip or a
// title bar of a different height says so once rather than in seven places.
//
// `grid` may be null: a layout without a tile view renders GH_PAGE_GRID as a
// list, which is why GhUiListVM serves both.
struct GhUiLayout {
    const char* id;
    const char* name;

    D2D1_RECT_F (*chrome)  (const GhUiChrome& c);
    void        (*list)    (const GhUiListVM& vm,     const D2D1_RECT_F& body);
    void        (*grid)    (const GhUiListVM& vm,     const D2D1_RECT_F& body);
    void        (*modal)   (const GhUiModalVM& vm);
    void        (*qr)      (const GhUiQrVM& vm,       const D2D1_RECT_F& body);
    void        (*progress)(const GhUiProgressVM& vm, const D2D1_RECT_F& body);
    void        (*message) (const GhUiMessageVM& vm,  const D2D1_RECT_F& body);

    // How many tiles `grid` puts in a row, for the page's own input handling:
    // RIGHT on a wall of covers moves by one and DOWN moves by a row, and only
    // the layout knows how wide a row is. May be null -- a layout without a
    // tile view, or one whose tile count is whatever `gridCols` asked for.
    //
    // Added after the first three layouts shipped, which is safe: their table
    // literals are positional aggregates, so the new member null-initialises
    // in each of them rather than shifting anything.
    int         (*cols)    (const GhUiListVM& vm);
};

// ---------------------------------------------------------------------------
// The registry
// ---------------------------------------------------------------------------
// Registration is explicit (GhUiLayoutsInit, defined by the header that pulls
// every layout in) rather than by static initialisers in each layout header.
// Static-init order across headers is exactly the kind of thing that works on
// the desktop harness and fails on the console, and there are three layouts to
// register, not thirty.
inline const GhUiLayout* g_ghUiLayouts[8] = {};
inline int               g_ghUiLayoutCount = 0;

inline void GhUiLayoutAdd(const GhUiLayout* l)
{
    if (!l || !l->id || g_ghUiLayoutCount >= 8) return;
    for (int i = 0; i < g_ghUiLayoutCount; ++i)
        if (std::strcmp(g_ghUiLayouts[i]->id, l->id) == 0) return;   // idempotent
    g_ghUiLayouts[g_ghUiLayoutCount++] = l;
}

inline const GhUiLayout* GhUiLayoutFind(const char* id)
{
    if (!id || !*id) return nullptr;
    for (int i = 0; i < g_ghUiLayoutCount; ++i)
        if (std::strcmp(g_ghUiLayouts[i]->id, id) == 0) return g_ghUiLayouts[i];
    return nullptr;
}

// The layout the active theme asks for. A theme naming a layout this build does
// not have still renders -- in the first registered layout, which is `list` --
// because a theme that arrived from the repository must never be able to leave
// the console with a blank screen.
inline const GhUiLayout* GhUiLayoutActive()
{
    if (g_ghUiLayoutCount <= 0) return nullptr;
    if (const GhUiLayout* l = GhUiLayoutFind(GhThemeCurrent().layout)) return l;
    return g_ghUiLayouts[0];
}

// ---------------------------------------------------------------------------
// Page entry points -- what a page's controller actually calls
// ---------------------------------------------------------------------------
// Each one paints a whole frame: background, chrome, body. The caller owns
// BeginDraw/EndDraw, because the launcher draws a page and then sometimes a
// modal over it inside one frame.
// Background and chrome only, returning the body rectangle. For the one page
// whose body is genuinely its own: the crash screen's log viewport, which is
// neither a row list at row pitch nor a paragraph -- it is a scrolling window
// onto kilobytes of arbitrary bytes. Everything that frames it still comes from
// the layout, so a structural theme reshapes the crash screen like any other.
inline D2D1_RECT_F GhUiPageChrome(const GhUiChrome& c)
{
    const GhUiLayout* l = GhUiLayoutActive();
    GhUiBackground(c.title.c_str());
    return (l && l->chrome) ? l->chrome(c) : GhUiFrame();
}

inline void GhUiPageList(const GhUiListVM& vm)
{
    const GhUiLayout* l = GhUiLayoutActive();
    if (!l || !l->list) return;
    GhUiBackground(vm.chrome.title.c_str());
    l->list(vm, l->chrome ? l->chrome(vm.chrome) : GhUiFrame());
}

#include "gh_console_home.h"
inline void GhUiPageGrid(const GhUiListVM& vm, uint32_t backdrop = 0, uint32_t session = 0)
{
    const GhUiLayout* l = GhUiLayoutActive();
    if (!l) return;
    GhUiBackground(vm.chrome.title.c_str());
    // The art provider checks the current library allowlist. Never retain a
    // bitmap across a sign-out, device reset or account switch.
    static ghhome::Fade fade;
    static uint32_t generation = 0;
    if (session != generation) { generation = session; fade = {}; }
    float amount = fade.Step(backdrop, GetTickCount64());
    if (!g_ghUiMotionEnabled) amount = 1.f;
    auto paint = [&](uint32_t app, float weight) {
        if (app && weight > 0.f) GhUiArtDraw(GhUiScreen(),app,GH_ART_HERO,.34f*weight,.42f);
    };
    paint(fade.previous, 1.f-amount);
    paint(fade.current, amount);
    const D2D1_RECT_F body = l->chrome ? l->chrome(vm.chrome) : GhUiFrame();
    if (l->grid) l->grid(vm, body);
    else if (l->list) l->list(vm, body);
}

// How wide a row of tiles is under the active layout, so that a page can map a
// pad direction onto an index without knowing which layout drew it. One under
// every layout that has no tile view at all, which is exactly right: there the
// grid rendered as a list, and a list is one column wide.
inline int GhUiPageCols(const GhUiListVM& vm)
{
    const GhUiLayout* l = GhUiLayoutActive();
    if (l && l->cols) { const int n = l->cols(vm); return n > 0 ? n : 1; }
    if (l && l->grid && vm.gridCols > 0) return vm.gridCols;
    return 1;
}

inline void GhUiPageModal(const GhUiModalVM& vm)
{
    const GhUiLayout* l = GhUiLayoutActive();
    if (!l || !l->modal) return;
    // A modal drawn over a page scrims it; one that owns the screen paints the
    // background itself. The launcher's uninstall prompt is the second kind.
    if (vm.overPage) GhUiScrim();
    else             GhUiBackground(vm.heading.c_str());
    l->modal(vm);
}

inline void GhUiPageQr(const GhUiQrVM& vm)
{
    const GhUiLayout* l = GhUiLayoutActive();
    if (!l || !l->qr) return;
    GhUiBackground(vm.chrome.title.c_str());
    l->qr(vm, l->chrome ? l->chrome(vm.chrome) : GhUiFrame());
}

// Keep the transfer counters inside the space reserved by the active theme's
// chrome. Measure the summary against that entire width. Narrow layouts can
// stack it before drawing the separate disk counters.
inline void GhUiTransferProgress(const GhUiProgressVM& vm, D2D1_RECT_F body, bool centered = false,
                                 bool fitPanel = false)
{
    const float s = g_ghUi.textScale;
    const float padX = fitPanel ? 24.f * s : 0.f;
    const float padY = fitPanel ? 18.f * s : 0.f;
    const float width = GhUiW(body) - 2.f * padX;
    if (width <= 0.f || GhUiH(body) <= 2.f * padY) return;

    const wchar_t* summaryFields[] = {vm.amount.c_str(), vm.rate.c_str(), vm.eta.c_str()};
    std::wstring summaries[3];
    int summaryRows = 0;
    for (const wchar_t* field : summaryFields) {
        if (!*field) continue;
        if (summaryRows) {
            auto joined = summaries[summaryRows - 1] + L"   \u00B7   " + field;
            if (GhUiMeasure(joined.c_str(), GH_TYPE_SMALL) + 4.f * s <= width) {
                summaries[summaryRows - 1] = std::move(joined);
                continue;
            }
        }
        summaries[summaryRows++] = field;
    }
    const float smallHeight = GhUiLineHeight(GH_TYPE_SMALL);
    const float metricHeight = GhUiLineHeight(GH_TYPE_LOG);
    const float headingHeight = vm.heading.empty() ? 0.f : GhUiLineHeight(GH_TYPE_ITEM);
    const float detailHeight = vm.detail.empty() ? 0.f : smallHeight;
    const float barHeight = 14.f * s;
    const float content = headingHeight + detailHeight + barHeight +
                          summaryRows * smallHeight + vm.lineCount * metricHeight;
    if (fitPanel) {
        body.bottom = (std::min)(body.bottom, body.top + content + 3.f * 14.f * s + 2.f * padY);
        GhUiPanel(body);
        GhUiSteelFins(D2D1::RectF(body.right - width * .22f, body.top, body.right,
                                  body.top + padY), s);
        body = GhUiInset(body, padX, padY);
    }
    const float height = GhUiH(body);
    const float spare = GhClampF(height - content, 0.f, height);
    const float gap = GhClampF(spare / 4.f, 0.f, 14.f * s);
    body.top += (spare - 3.f * gap) * 0.35f;

    const auto alignment = centered ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING;
    const auto take = [&](float h) { return GhUiCutTop(body, GhClampF(h, 0.f, GhUiH(body))); };
    const auto row = [&](const wchar_t* text, int type, float h, int role) {
        if (*text && GhUiH(body) > 0.f)
            GhUiTextDraw(text, type, take(h), role, alignment);
    };

    row(vm.heading.c_str(), GH_TYPE_ITEM, headingHeight, GH_ROLE_TEXT_ON_BG);
    row(vm.detail.c_str(), GH_TYPE_SMALL, detailHeight, GH_ROLE_TEXT_DIM_ON_BG);
    take(gap);
    auto bar = take(barHeight);
    if (centered) bar = GhUiInset(bar, width * 0.19f, 0.f);
    if (GhUiH(bar) > 0.f)
        GhUiProgressBar(bar, vm.frac, vm.frac >= 0.f ? 0.f : GhUiAnimPhase());
    take(gap);
    for (int i = 0; i < summaryRows; ++i)
        row(summaries[i].c_str(), GH_TYPE_SMALL, smallHeight, GH_ROLE_TEXT_ON_BG);
    take(gap);
    for (int i = 0; i < vm.lineCount; ++i)
        row(vm.lines[i].c_str(), GH_TYPE_LOG, metricHeight, GH_ROLE_TEXT_DIM_ON_BG);
}

inline void GhUiPageProgress(const GhUiProgressVM& vm)
{
    const GhUiLayout* l = GhUiLayoutActive();
    if (!l || !l->progress) return;
    GhUiBackground(vm.chrome.title.c_str());
    l->progress(vm, l->chrome ? l->chrome(vm.chrome) : GhUiFrame());
}

inline void GhUiPageMessage(const GhUiMessageVM& vm)
{
    const GhUiLayout* l = GhUiLayoutActive();
    if (!l || !l->message) return;
    GhUiBackground(vm.chrome.title.c_str());
    l->message(vm, l->chrome ? l->chrome(vm.chrome) : GhUiFrame());
}
