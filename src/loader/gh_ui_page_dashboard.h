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
    bool crashSharing = false;
    bool diagnosticExport = true;
};

inline bool GhDashboardSteelTheme()
{
    return std::strcmp(GhThemeCurrent().layout, "nexia-console") == 0;
}

// Keep this chassis detail outside the text column so the focus blade
// remains the strongest edge.
inline void GhDashboardFins(const D2D1_RECT_F& area, float scale)
{
    auto* edge = GhUiBrush(GH_ROLE_EDGE);
    if (!edge) return;
    const float opacity = edge->GetOpacity();
    g_ghUi.dc->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < 8; ++i) {
        const float x = area.right - (i * 22.f + 8.f) * scale;
        const float cut = (area.bottom - area.top) * .55f;
        edge->SetOpacity(opacity * (i % 3 == 0 ? .28f : .12f));
        g_ghUi.dc->DrawLine(D2D1::Point2F(x + cut, area.top), D2D1::Point2F(x, area.bottom),
                           edge, (i % 3 == 0 ? 9.f : 2.f) * scale);
    }
    edge->SetOpacity(opacity);
    g_ghUi.dc->PopAxisAlignedClip();
}

inline void GhDashboardOrb(const D2D1_RECT_F& area, float scale, bool librarySymbol)
{
    if (!GhDashboardSteelTheme()) return;
    auto* edge = GhUiBrush(GH_ROLE_EDGE);
    auto* panel = GhUiBrush(GH_ROLE_PANEL);
    auto* raised = GhUiBrush(GH_ROLE_PANEL_ALT);
    auto* accent = GhUiBrush(GH_ROLE_ACCENT);
    if (!edge || !panel || !raised || !accent) return;
    const float horizontal = area.right - area.left;
    const float vertical = area.bottom - area.top;
    if (horizontal <= 0.f || vertical <= 0.f) return;
    const float radius = (std::min)(horizontal * .36f, vertical * .35f);
    const auto center = D2D1::Point2F(area.left + horizontal * .62f, area.top + vertical * .5f);

    g_ghUi.dc->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_ALIASED);
    GhDashboardFins(area, scale);
    const float panelOpacity = panel->GetOpacity();
    const float raisedOpacity = raised->GetOpacity();
    const float edgeOpacity = edge->GetOpacity();
    const float accentOpacity = accent->GetOpacity();
    raised->SetOpacity(raisedOpacity * .20f);
    for (int i = 0; i < 12; ++i) {
        const float falloff = 1.f - i * .044f;
        g_ghUi.dc->FillEllipse(D2D1::Ellipse(center, radius * 1.5f * falloff, radius * 1.3f * falloff), raised);
    }
    panel->SetOpacity(panelOpacity * .78f);
    g_ghUi.dc->FillEllipse(D2D1::Ellipse(center, radius, radius), panel);
    edge->SetOpacity(edgeOpacity * .57f);
    g_ghUi.dc->DrawEllipse(D2D1::Ellipse(center, radius * 1.20f, radius * 1.20f), edge, scale);
    g_ghUi.dc->DrawEllipse(D2D1::Ellipse(center, radius, radius), edge, 2.f * scale);
    edge->SetOpacity(edgeOpacity * .30f);
    g_ghUi.dc->DrawEllipse(D2D1::Ellipse(center, radius * .82f, radius * .82f), edge, scale);
    g_ghUi.dc->DrawEllipse(D2D1::Ellipse(center, radius * 1.35f, radius * .32f), edge, scale);
    g_ghUi.dc->DrawEllipse(D2D1::Ellipse(center, radius * .34f, radius * 1.18f), edge, scale);

    const float terminalX = center.x + radius * .84f;
    const float terminalY = center.y - radius * .55f;
    g_ghUi.dc->DrawLine(D2D1::Point2F(terminalX, terminalY),
                       D2D1::Point2F(terminalX + 24.f * scale, terminalY - 24.f * scale), edge, scale);
    g_ghUi.dc->DrawLine(D2D1::Point2F(terminalX + 24.f * scale, terminalY - 24.f * scale),
                       D2D1::Point2F(area.right - 12.f * scale, terminalY - 24.f * scale), edge, scale);
    accent->SetOpacity(accentOpacity * .70f);
    g_ghUi.dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(terminalX, terminalY),
                                         3.f * scale, 3.f * scale), accent);
    if (librarySymbol) {
        panel->SetOpacity(panelOpacity);
        edge->SetOpacity(edgeOpacity);
        const float icon = radius * .34f;
        for (int i = 2; i >= 0; --i) {
            const float d = i * icon * .22f;
            const auto sheet = D2D1::RectF(center.x - icon + d, center.y - icon * 1.24f - d,
                                           center.x + icon + d, center.y + icon * 1.24f - d);
            g_ghUi.dc->FillRectangle(sheet, panel);
            g_ghUi.dc->DrawRectangle(sheet, i == 0 ? accent : edge, 2.f * scale);
            if (!i) {
                for (int rule = 0; rule < 3; ++rule) {
                    const float y = sheet.top + (.54f + rule * .46f) * icon;
                    g_ghUi.dc->DrawLine(D2D1::Point2F(sheet.left + icon * .40f, y),
                                       D2D1::Point2F(sheet.right - icon * .40f, y), edge, 2.f * scale);
                }
            }
        }
    }
    panel->SetOpacity(panelOpacity);
    raised->SetOpacity(raisedOpacity);
    edge->SetOpacity(edgeOpacity);
    accent->SetOpacity(accentOpacity);
    g_ghUi.dc->PopAxisAlignedClip();
}

inline void GhDashboardCard(const D2D1_RECT_F& rect, bool focused, float scale)
{
    GhUiRowBg(rect, focused, true);
    GhUiStroke(GhUiInset(rect, 1.f, 1.f), GH_ROLE_EDGE, GhThemeCurrent().radius, scale);
    if (GhDashboardSteelTheme() && !focused) {
        GhUiFill(D2D1::RectF(rect.left + 2.f * scale, rect.top + 14.f * scale,
                             rect.left + 5.f * scale, rect.bottom - 14.f * scale), GH_ROLE_EDGE, 0.f);
    }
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
    GhUiFocusPaint motion(ghuimotion::Part::Home, unsigned(GhDashboardAction::Library), rect, focused);
    GhDashboardCard(rect, focused, scale);
    const bool compact = vm.recentName && *vm.recentName;
    const float pad = 28.f * scale;
    const int titleType = compact ? GH_TYPE_ITEM : GH_TYPE_TITLE;
    const int countType = compact ? GH_TYPE_SMALL : GH_TYPE_ITEM;
    const float titleHeight = GhUiLineHeight(titleType);
    const float line = GhUiLineHeight(countType);
    const float top = compact ? rect.top + 16.f * scale : (rect.top + rect.bottom) * 0.5f - titleHeight;
    const float motifLeft = rect.left + (rect.right - rect.left) * .49f;
    const float textRight = compact || !GhDashboardSteelTheme() ? rect.right - 72.f * scale :
        motifLeft + 48.f * scale;
    if (!compact) {
        GhDashboardOrb(D2D1::RectF(motifLeft, rect.top + 4.f * scale,
                                   rect.right - 4.f * scale, rect.bottom - 4.f * scale), scale, true);
    } else if (GhDashboardSteelTheme()) {
        GhDashboardFins(D2D1::RectF(rect.right - 210.f * scale, rect.top + 3.f * scale,
                                    rect.right - 3.f * scale, rect.bottom - 3.f * scale), scale);
    }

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
    if (compact || !GhDashboardSteelTheme()) GhDashboardChevron(rect, focused, scale);
}

inline void GhDashboardDrawRecent(const D2D1_RECT_F& rect,
                                  const GhDashboardPageContext& vm, float scale)
{
    const bool focused = vm.menu.Focus() == GhDashboardAction::Recent;
    GhUiFocusPaint motion(ghuimotion::Part::Home, unsigned(GhDashboardAction::Recent), rect, focused);
    GhDashboardCard(rect, focused, scale);
    const float pad = 28.f * scale;
    const float labelHeight = GhUiLineHeight(GH_TYPE_SMALL);
    const float titleHeight = GhUiLineHeight(GH_TYPE_TITLE);
    const float left = rect.left + pad;
    const float coverHeight = rect.bottom - rect.top - 2.f * pad;
    const float coverWidth = coverHeight * 2.f / 3.f;
    const auto cover = D2D1::RectF(rect.right - pad - coverWidth, rect.top + pad,
                                  rect.right - pad, rect.bottom - pad);
    const bool art = vm.recentApp && coverHeight > 44.f * scale &&
                     GhUiArtDraw(cover, vm.recentApp, GH_ART_COVER, 1.f, .40f);
    if (art) {
        GhUiStroke(cover, GH_ROLE_EDGE, 0.f, 2.f * scale);
    } else {
        const float motifLeft = rect.left + (rect.right - rect.left) * .56f;
        GhDashboardOrb(D2D1::RectF(motifLeft, rect.top + 4.f * scale,
                                   rect.right - 4.f * scale, rect.bottom - 4.f * scale), scale, false);
    }

    const float right = art ? cover.left - 24.f * scale :
        rect.left + (rect.right - rect.left) * (GhDashboardSteelTheme() ? .66f : .91f);
    const float top = (rect.top + rect.bottom - 2.f * labelHeight - titleHeight) * .5f - 6.f * scale;
    const float titleTop = top + labelHeight + 6.f * scale;
    const float titleBottom = titleTop + titleHeight;
    GhUiTextDraw(L"Last played", GH_TYPE_SMALL,
        D2D1::RectF(left, top, right, top + labelHeight), GhUiRowTextRole(focused, GH_ROLE_TEXT_DIM));
    GhUiTextDraw(vm.recentName, GH_TYPE_TITLE,
        D2D1::RectF(left, titleTop, right, titleBottom), GhUiRowTextRole(focused));
    GhUiTextDraw(vm.recentDetail, GH_TYPE_SMALL,
        D2D1::RectF(left, titleBottom + 5.f * scale, right, titleBottom + 5.f * scale + labelHeight),
        GhUiRowTextRole(focused, GH_ROLE_TEXT_DIM));
    if (!GhDashboardSteelTheme() && !art)
        GhDashboardChevron(D2D1::RectF(rect.left, titleTop, rect.right, titleBottom), focused, scale);
}

inline void GhDashboardDrawConsoleCard(const D2D1_RECT_F& rect, bool focused,
                                       const wchar_t* title, const wchar_t* detail, float scale)
{
    GhDashboardCard(rect, focused, scale);
    if (GhDashboardSteelTheme()) {
        GhDashboardFins(D2D1::RectF(rect.right - 126.f * scale, rect.top + 3.f * scale,
                                    rect.right - 3.f * scale, rect.bottom - 3.f * scale), scale * .68f);
    }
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
        GhUiFocusPaint motion(ghuimotion::Part::Home, unsigned(action), rect, focused);
        if (action == GhDashboardAction::Packages) {
            const auto updates = GhDashboardPackagesStatus(vm.updates);
            GhDashboardDrawConsoleCard(rect, focused, L"Packages", updates.c_str(), scale);
        } else if (action == GhDashboardAction::Themes) {
            GhDashboardDrawConsoleCard(rect, focused, L"Themes", GhThemeCurrent().name, scale);
        } else {
            const wchar_t* detail = vm.crashSharing ? (vm.diagnosticExport ? L"Crash sharing and local ZIP"
                : L"Crash sharing settings") : L"Export a local ZIP";
            GhDashboardDrawConsoleCard(rect, focused, L"Diagnostics", detail, scale);
        }
    }
}
