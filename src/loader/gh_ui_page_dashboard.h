// Native dashboard presentation, shared with the off-console renderer.
#pragma once

#include "gh_ui_dashboard.h"
#include "gh_ui_layout.h"

struct GhDashboardPageContext {
    const GhDashboardMenu& menu;
    int installed;
    int available;
    int updates;
    const wchar_t* recentName = nullptr;
    const wchar_t* recentDetail = nullptr;
    uint32_t recentApp = 0;
};

inline void GhDashboardCard(const D2D1_RECT_F& rect, bool focused, float scale)
{
    GhUiRowBg(rect, focused, true);
    GhUiStroke(GhUiInset(rect, 1.f, 1.f), GH_ROLE_EDGE, GhThemeCurrent().radius, scale);
}

inline void GhDashboardChevron(const D2D1_RECT_F& card, bool focused, float scale)
{
    const float x = card.right - 42.f * scale;
    const float y = (card.top + card.bottom) * 0.5f;
    if (auto* ink = GhUiBrush(focused ? GH_ROLE_ACCENT : GH_ROLE_TEXT_DIM)) {
        g_ghUi.dc->DrawLine(D2D1::Point2F(x, y - 7.f * scale),
                           D2D1::Point2F(x + 7.f * scale, y), ink, 2.f * scale);
        g_ghUi.dc->DrawLine(D2D1::Point2F(x + 7.f * scale, y),
                           D2D1::Point2F(x, y + 7.f * scale), ink, 2.f * scale);
    }
}

inline void GhDashboardDrawLibrary(const D2D1_RECT_F& rect,
                                   const GhDashboardPageContext& vm, float scale)
{
    const bool focused = vm.menu.Focus() == GhDashboardAction::Library;
    GhDashboardCard(rect, focused, scale);
    const bool compact = vm.recentName && *vm.recentName;
    const float pad = 28.f * scale;
    const int titleType = compact ? GH_TYPE_ITEM : GH_TYPE_TITLE;
    const int countType = compact ? GH_TYPE_SMALL : GH_TYPE_ITEM;
    const float titleHeight = GhUiLineHeight(titleType);
    const float line = GhUiLineHeight(countType);
    const float top = compact ? rect.top + 16.f * scale : (rect.top + rect.bottom) * 0.5f - titleHeight;
    const float textRight = rect.right - (compact ? 72.f : 160.f) * scale;
    const int ink = GhUiRowTextRole(focused);
    GhUiTextDraw(L"Library", titleType,
        D2D1::RectF(rect.left + pad, top, textRight, top + titleHeight), ink);
    const std::wstring installed = GhDashboardLibraryStatus(vm.installed);
    GhUiTextDraw(installed.c_str(), countType,
        D2D1::RectF(rect.left + pad, top + titleHeight + 10.f * scale, textRight,
                    top + titleHeight + 10.f * scale + line),
        GhUiRowTextRole(focused, GH_ROLE_TEXT_DIM));
    if (vm.available > 0) {
        const std::wstring available = std::to_wstring(vm.available) + L" available to install";
        GhUiTextDraw(available.c_str(), GH_TYPE_SMALL,
            D2D1::RectF(rect.left + pad, top + titleHeight + line + 14.f * scale,
                        textRight, rect.bottom - (compact ? 10.f * scale : pad)),
            GhUiRowTextRole(focused, GH_ROLE_TEXT_DIM), DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    }
    if (compact) {
        GhDashboardChevron(rect, focused, scale);
        return;
    }

    // The empty library gets a library symbol instead of mock game art.
    const float x = rect.right - 110.f * scale;
    const float y = (rect.top + rect.bottom) * 0.5f;
    const float symbolScale = 1.55f * scale;
    const int edge = focused ? GH_ROLE_ACCENT : GH_ROLE_EDGE;
    for (int offset = 2; offset >= 0; --offset) {
        const float d = 8.f * symbolScale * offset;
        const D2D1_RECT_F box = D2D1::RectF(x - 28.f * symbolScale + d, y - 38.f * symbolScale - d,
                                          x + 28.f * symbolScale + d, y + 38.f * symbolScale - d);
        GhUiFill(box, GH_ROLE_PANEL, 0.f);
        GhUiStroke(box, edge, 0.f, 2.f * scale);
        if (!offset) {
            for (int line = 0; line < 3; ++line) {
                const float yy = box.top + (20.f + line * 13.f) * symbolScale;
                GhUiFill(D2D1::RectF(box.left + 12.f * symbolScale, yy,
                                     box.right - 12.f * symbolScale, yy + 2.f * symbolScale), edge, 0.f);
            }
        }
    }
}

inline void GhDashboardDrawRecent(const D2D1_RECT_F& rect,
                                  const GhDashboardPageContext& vm, float scale)
{
    const bool focused = vm.menu.Focus() == GhDashboardAction::Recent;
    GhDashboardCard(rect, focused, scale);
    const float pad = 28.f * scale;
    const float labelHeight = GhUiLineHeight(GH_TYPE_SMALL);
    const float titleHeight = GhUiLineHeight(GH_TYPE_TITLE);
    const float left = rect.left + pad;
    const float top = rect.top + pad;
    const float right = rect.right - 68.f * scale;

    const float captionBottom = rect.bottom - pad;
    const float titleBottom = captionBottom - labelHeight - 5.f * scale;
    const float titleTop = titleBottom - titleHeight;
    const float imageTop = top + labelHeight + 10.f * scale;
    const float imageBottom = titleTop - 10.f * scale;
    if (vm.recentApp && imageBottom > imageTop + 30.f * scale)
        GhUiArtDraw(D2D1::RectF(left, imageTop, rect.right - pad, imageBottom),
                    vm.recentApp, GH_ART_HERO);

    GhUiTextDraw(L"Last played", GH_TYPE_SMALL,
        D2D1::RectF(left, top, right, top + labelHeight), GhUiRowTextRole(focused, GH_ROLE_TEXT_DIM));
    GhUiTextDraw(vm.recentName, GH_TYPE_TITLE,
        D2D1::RectF(left, titleTop, right, titleBottom), GhUiRowTextRole(focused));
    GhUiTextDraw(vm.recentDetail, GH_TYPE_SMALL,
        D2D1::RectF(left, titleBottom + 5.f * scale, right, captionBottom),
        GhUiRowTextRole(focused, GH_ROLE_TEXT_DIM));
    GhDashboardChevron(D2D1::RectF(rect.left, titleTop, rect.right, titleBottom), focused, scale);
}

inline void GhDashboardDrawConsoleCard(const D2D1_RECT_F& rect, bool focused,
                                       const wchar_t* title, const wchar_t* detail, float scale)
{
    GhDashboardCard(rect, focused, scale);
    const float line = GhUiLineHeight(GH_TYPE_ITEM);
    const float smallHeight = GhUiLineHeight(GH_TYPE_SMALL);
    const float top = (rect.top + rect.bottom - line - smallHeight) * 0.5f;
    const float left = rect.left + 24.f * scale;
    const float right = rect.right - 64.f * scale;
    GhUiTextDraw(title, GH_TYPE_ITEM, D2D1::RectF(left, top, right, top + line),
                 GhUiRowTextRole(focused));
    GhUiTextDraw(detail, GH_TYPE_SMALL, D2D1::RectF(left, top + line, right, top + line + smallHeight),
                 GhUiRowTextRole(focused, GH_ROLE_TEXT_DIM));
    GhDashboardChevron(rect, focused, scale);
}

inline void GhUiPageDashboard(const GhDashboardPageContext& vm)
{
    GhUiChrome chrome;
    chrome.title.set(GhDashboardLabelsFor(1, 0).title);
    chrome.subline.set(L"Home");
    chrome.addHint(GH_GLYPH_NONE, L"D-pad  Move");
    chrome.addHint(GH_GLYPH_A, L"Open");
    chrome.addHint(GH_GLYPH_B, L"Library");
    const auto body = GhUiPageChrome(chrome);
    const float width = body.right - body.left;
    const float height = body.bottom - body.top;
    if (width <= 0.f || height <= 0.f) return;

    const float scale = (std::min)(width / 1620.f, height / 650.f);
    const float gap = 18.f * scale;
    const float leftEnd = body.left + (width - gap) * .64f;
    const float rightStart = leftEnd + gap;
    const float groupHeight = (std::min)(height, 650.f * scale);
    const float top = body.top + (height - groupHeight) * 0.5f;
    const float bottom = top + groupHeight;
    float libraryTop = top;
    if (vm.recentName && *vm.recentName) {
        const float recentBottom = top + (groupHeight - gap) * .58f;
        GhDashboardDrawRecent(D2D1::RectF(body.left, top, leftEnd, recentBottom), vm, scale);
        libraryTop = recentBottom + gap;
    }
    GhDashboardDrawLibrary(D2D1::RectF(body.left, libraryTop, leftEnd, bottom), vm, scale);

    const int count = vm.menu.ConsoleCount();
    const float rowHeight = (groupHeight - gap * (count - 1)) / count;
    for (int row = 0; row < count; ++row) {
        const float y = top + row * (rowHeight + gap);
        const auto rect = D2D1::RectF(rightStart, y, body.right, y + rowHeight);
        const auto action = vm.menu.ConsoleAction(row);
        const bool focused = vm.menu.Focus() == action;
        if (action == GhDashboardAction::Packages) {
            const auto updates = GhDashboardPackagesStatus(vm.updates);
            GhDashboardDrawConsoleCard(rect, focused, L"Packages", updates.c_str(), scale);
        } else if (action == GhDashboardAction::Themes) {
            GhDashboardDrawConsoleCard(rect, focused, L"Themes", GhThemeCurrent().name, scale);
        } else {
            GhDashboardDrawConsoleCard(rect, focused, L"Diagnostics", L"Export a local ZIP", scale);
        }
    }
}
