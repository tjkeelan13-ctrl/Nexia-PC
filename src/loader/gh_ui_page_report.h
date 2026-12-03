// Native receipt card and controller actions, also rendered by the host preview.
#pragma once
#include "gh_crash_report_controls.h"
#include "gh_ui_page_dashboard.h"

inline void GhUiReportMark(ghreportui::Mark mark, D2D1_POINT_2F center, float radius, ID2D1Brush* ink)
{
    if (!ink) return;
    const auto point = [&](float x, float y) { return D2D1::Point2F(center.x + radius * x, center.y + radius * y); };
    const auto line = [&](float x1, float y1, float x2, float y2) {
        g_ghUi.dc->DrawLine(point(x1, y1), point(x2, y2), ink, radius * .09f);
    };
    g_ghUi.dc->DrawEllipse(D2D1::Ellipse(center, radius, radius), ink, radius * .065f);
    using Mark = ghreportui::Mark;
    switch (mark) {
    case Mark::Check:
        line(-.45f, .01f, -.11f, .34f);
        line(-.11f, .34f, .49f, -.34f);
        break;
    case Mark::Clock:
        line(0, -.52f, 0, 0);
        line(0, 0, .34f, .2f);
        break;
    case Mark::Warning:
        line(0, -.50f, 0, .11f);
        g_ghUi.dc->FillEllipse(D2D1::Ellipse(point(0, .42f), radius * .07f, radius * .07f), ink);
        break;
    case Mark::Envelope:
        g_ghUi.dc->DrawRectangle(D2D1::RectF(center.x - radius * .54f, center.y - radius * .32f,
            center.x + radius * .54f, center.y + radius * .32f), ink, radius * .065f);
        line(-.50f, -.27f, 0, .07f);
        line(0, .07f, .50f, -.27f);
        break;
    }
}

namespace ghreportmetro {
using ghmetro::Type;

// The same type scale, safe area and illustrations as the dashboard, with
// wrapped text in the large tile for long receipts and privacy disclosures.
inline void Copy(const wchar_t* str, Type type, D2D1_RECT_F& available, unsigned color)
{
    if (!str || !*str || available.bottom <= available.top) return;
    auto* font = g_ghUi.dashboardFormats[int(type)].get();
    auto* ink = ghmetro::Brush(color);
    GhCom<IDWriteTextLayout> layout;
    if (!font || !ink || FAILED(g_ghUi.dw->CreateTextLayout(str, UINT32(wcslen(str)), font,
            GhUiW(available), GhUiH(available), layout.put()))) return;
    layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    g_ghUi.dc->PushAxisAlignedClip(available, D2D1_ANTIALIAS_MODE_ALIASED);
    g_ghUi.dc->DrawTextLayout(D2D1::Point2F(available.left, available.top), layout.get(), ink);
    g_ghUi.dc->PopAxisAlignedClip();
    DWRITE_TEXT_METRICS metrics{};
    if (SUCCEEDED(layout->GetMetrics(&metrics))) available.top += metrics.height;
}

inline GhMetroFrame Chrome(const wchar_t* title)
{
    const auto f = ghmetro::Frame();
    GhUiBeginMotionFrame(title);
    ghmetro::PrepareType(f.unit * g_ghUi.textScale);
    GhMetroBackdrop(GhUiScreen());
    ghmetro::Text(title, Type::Tab, ghmetro::Rect(f.header), ghmetro::Color(GH_ROLE_TEXT_ON_BG));
    ghmetro::Text(L"nexia pc", Type::Brand, ghmetro::Rect(f.brand), ghmetro::Color(GH_ROLE_TEXT_ON_BG), DWRITE_TEXT_ALIGNMENT_TRAILING);
    const auto bar = ghmetro::Rect(f.footer);
    const float fs = f.unit * g_ghUi.textScale;
    float x = bar.left;
    ghmetro::Hint(x, bar, fs, L"A", L"Select", 0x197342, 85);
    ghmetro::Hint(x, bar, fs, L"B", L"Back", 0x8E3F3E, 90);
    return f;
}

inline void Tile(const D2D1_RECT_F& area, const wchar_t* label, GhMetroGlyph glyph,
                 bool selected, unsigned id, float unit, bool enabled = true)
{
    GhUiFocusPaint motion(ghuimotion::Part::Choice, id, area, selected);
    ghmetro::Panel(area,ghmetro::Color(!enabled ? GH_ROLE_BG : selected ? GH_ROLE_SELECTION : GH_ROLE_PANEL_ALT),unit);
    const float iconSize = (std::min)(GhUiH(area) * .58f, 116.f * unit);
    const float mid = (area.left + area.right) * .5f;
    const float labelH = (std::min)(GhUiH(area) * .43f, 50.f * unit * g_ghUi.textScale);
    const float iconTop = area.top + (GhUiH(area) - labelH - iconSize) * .5f;
    const auto art = D2D1::RectF(mid - iconSize * .5f, iconTop, mid + iconSize * .5f, iconTop + iconSize);
    GhMetroTileGlyph(art, glyph);
    ghmetro::Text(label, Type::Tile, D2D1::RectF(area.left + 14.f * unit, area.bottom - labelH - 8.f * unit,
        area.right - 8.f * unit, area.bottom - 5.f * unit), enabled ? ghmetro::white : ghmetro::Color(GH_ROLE_TEXT_DIM));
    if (selected) ghmetro::Focus(area,unit);
}

inline D2D1_RECT_F Button(const GhMetroFrame& f, int i, int count)
{
    const auto box = ghmetro::Rect(f.board);
    const float x = box.left + GhUiW(box) * .645f + f.gap;
    const float h = (GhUiH(box) - (count - 1) * f.gap) / count;
    const float y = box.top + i * (h + f.gap);
    return D2D1::RectF(x, y, box.right, y + h);
}

inline D2D1_RECT_F Summary(const GhMetroFrame& f, const wchar_t* heading,
                           const wchar_t* status, ghreportui::Mark mark)
{
    const auto board = ghmetro::Rect(f.board);
    const float s = f.unit;
    const auto panel = D2D1::RectF(board.left, board.top, board.left + GhUiW(board) * .645f, board.bottom);
    GhMetroFeatureArt(panel, false);
    ghmetro::Fill(panel, ghmetro::Color(GH_ROLE_PANEL), .88f);
    auto in = GhUiInset(panel, 34.f * s, 34.f * s);
    const float radius = 24.f * s;
    const float cy = in.top + radius;
    GhUiReportMark(mark, D2D1::Point2F(in.left + radius, cy), radius,
        ghmetro::Brush(mark == ghreportui::Mark::Warning ? 0xFFB385 : ghmetro::Color(GH_ROLE_ACCENT)));
    ghmetro::Text(L"Private inbox", Type::Detail, D2D1::RectF(in.left + radius * 2.f + 14.f * s,
        in.top, in.right, in.top + radius * 2.f), ghmetro::Color(GH_ROLE_TEXT));
    in.top += radius * 2.f + 12.f * s;
    Copy(heading, Type::Feature, in, ghmetro::white);
    in.top += 9.f * s;
    Copy(status, Type::Detail, in, ghmetro::Color(GH_ROLE_TEXT_DIM_ON_BG));
    in.top += 10.f * s;
    return in;
}

inline void Report(const ghcollect::DeliveryView& view, ghreportui::Action selected, bool exportZip, const wchar_t* localStatus)
{
    using namespace ghreportui;
    const auto f = Chrome(L"crash reports");
    const auto msg = Describe(view);
    auto in = Summary(f, msg.title, msg.text, msg.mark);
    if (msg.mark == Mark::Check) {
        const auto label = L"Receipt  " + std::wstring(view.receipt.begin(), view.receipt.end());
        Copy(label.c_str(), Type::Detail, in, ghmetro::Color(GH_ROLE_ACCENT));
        in.top += 9.f * f.unit;
    }
    if (localStatus) { Copy(localStatus, Type::Detail, in, ghmetro::Color(GH_ROLE_ACCENT)); in.top += 9.f * f.unit; }
    in.top = (std::max)(in.top, in.bottom - 122.f * f.unit * g_ghUi.textScale);
    Copy(L"Shares the build, known title, error codes and available loader events. Raw logs stay on this console. Reports expire after three days.",
        Type::Detail, in, ghmetro::Color(GH_ROLE_TEXT_DIM));
    const Menu menu(msg.send != nullptr, exportZip);
    for (int i = 0;i < menu.count;++i) {
        const auto action = menu.actions[i];
        const auto label = action == Action::Send ? msg.send : action == Action::Sharing ? L"Sharing settings" : L"Export ZIP";
        const auto glyph = action == Action::Send ? GhMetroGlyph::Diagnostics : action == Action::Sharing ? GhMetroGlyph::Settings : GhMetroGlyph::Packages;
        Tile(Button(f, i, menu.count), label, glyph, menu.Move(selected, 0)==action, 910 + unsigned(action), f.unit);
    }
}

inline void Sharing(int selected, bool sharing, const wchar_t* capture, const wchar_t* captureAction, bool canArm, bool failed)
{
    const auto f = Chrome(L"sharing settings");
    auto in = Summary(f, selected ? L"Capture next launch" : L"Automatic crash reports",
        failed ? L"Could not save that change." : selected ? capture : sharing ? L"Sharing is on" : L"Sharing is off",
        failed ? ghreportui::Mark::Warning : ghreportui::Mark::Envelope);
    Copy(selected
        ? L"Share checkpoints and any failure summary for one game launch. If Nexia closes, the inbox keeps its last stage for three days. A checkpoint alone does not confirm a crash."
#ifdef GH_NEXIA_MEMORY_EXPERIMENT_SHARING
        : L"Share game launch checkpoints, failure summaries and synthetic memory test results. The private Nexia inbox keeps them for three days.",
#else
        : L"Share a launch checkpoint while a game runs and a summary if it fails. Completed games close their checkpoint. Private records expire after three days. Raw logs stay here.",
#endif
        Type::Detail, in, ghmetro::Color(GH_ROLE_TEXT_DIM_ON_BG));
    Tile(Button(f, 0, 2), sharing ? L"Disable auto reports" : L"Enable auto reports",
        GhMetroGlyph::Diagnostics, selected == 0, 920, f.unit);
    Tile(Button(f, 1, 2), sharing ? L"Covered automatically" : captureAction, GhMetroGlyph::Recent, selected == 1 && canArm, 921, f.unit, canArm);
}
} // namespace ghreportmetro

inline void GhUiPageReportSharing(int selected, bool sharing, const wchar_t* captureState, const wchar_t* captureAction,
                                  bool canArm, bool failed)
{
    if (GhDashboardSteelTheme()) {
        ghreportmetro::Sharing(selected, sharing, captureState, captureAction, canArm, failed);
        GhUiRevealMenu(ghuimotion::MenuPage::Sharing);
        return;
    }
    struct Settings { bool sharing; const wchar_t* capture; } settings{sharing, captureState};
    GhUiListVM vm;
    vm.chrome.title.set(L"Sharing settings");
    vm.chrome.addHint(GH_GLYPH_UPDOWN, L"Move");
    if (!selected || canArm)
        vm.chrome.addHint(GH_GLYPH_A, !selected ? (sharing ? L"Turn off" : L"Turn on")
            : captureAction);
    vm.chrome.addHint(GH_GLYPH_B, L"Back");
    vm.count = 2;
    vm.sel = selected;
    vm.ctx = &settings;
    vm.fill = [](void* context, int row, GhUiRow& item) {
        const auto& s = *static_cast<const Settings*>(context);
        if (row == 0) {
            item.title.set(L"Automatic crash reports");
            item.right.set(s.sharing ? L"On" : L"Off");
        } else {
            item.title.set(L"Capture next launch");
            item.right.set(s.sharing ? L"Covered automatically" : s.capture);
            item.disabled = s.sharing;
        }
    };
    if (failed) vm.chrome.status.set(L"Could not save that change.");
    if (selected == 0) {
#ifdef GH_NEXIA_MEMORY_EXPERIMENT_SHARING
        vm.detail.set(L"Share launch checkpoints, failure summaries and synthetic memory test results with the private Nexia PC inbox for three days.");
#else
        vm.detail.set(L"Share launch checkpoints and failure summaries with the private Nexia PC inbox. Records expire after three days.");
#endif
        vm.detail2.set(L"Shares the build, known title, error codes and available loader events. Raw logs stay on the console.");
    } else {
        vm.detail.set(L"Share checkpoints and any failure summary during one launch. The inbox keeps the latest stage for three days.");
        vm.detail2.set(L"If Nexia closes, the last checkpoint may help locate the failure. A checkpoint alone does not confirm a crash.");
    }
    GhUiPageList(vm);
    GhUiRevealMenu(ghuimotion::MenuPage::Sharing);
}

inline void GhUiPageCrashReport(const ghcollect::DeliveryView& view, ghreportui::Action selected,
                                bool exportEnabled, const wchar_t* localStatus = nullptr)
{
    if (GhDashboardSteelTheme()) {
        ghreportmetro::Report(view, selected, exportEnabled, localStatus);
        GhUiRevealMenu(ghuimotion::MenuPage::Reports);
        return;
    }
    using namespace ghreportui;
    const auto msg = Describe(view);
    const Menu menu(msg.send != nullptr, exportEnabled);
    GhUiChrome chrome;
    chrome.title.set(L"Crash reports");
    chrome.addHint(GH_GLYPH_LEFTRIGHT, L"Move");
    chrome.addHint(GH_GLYPH_A, L"Select");
    chrome.addHint(GH_GLYPH_B, L"Back");
    const auto body = GhUiPageChrome(chrome);
    const float w = GhUiW(body), h = GhUiH(body);
    if (w < 1.f || h < 1.f) return;
    const float s = (std::min)(w / 1360.f, h / 570.f);
    const float left = body.left + (w - 1360.f * s) * .5f;
    const float right = left + 1360.f * s;
    const float top = body.top + (h - 550.f * s) * .5f;
    const float pad = 32.f * s;
    const auto card = D2D1::RectF(left, top, right, top + 300.f * s);
    GhUiFill(card, GH_ROLE_PANEL, 0.f);
    const auto icon = D2D1::RectF(left, top, left + 190.f * s, card.bottom);
    GhUiFill(icon, GH_ROLE_PANEL_ALT, 0.f);
    GhUiReportMark(msg.mark, D2D1::Point2F((icon.left + icon.right) * .5f, (icon.top + icon.bottom) * .5f), 53.f * s, GhUiBrush(msg.mark == Mark::Warning ? GH_ROLE_WARN : GH_ROLE_ACCENT));
    auto words = D2D1::RectF(icon.right + pad, top + 24.f * s, right - pad, card.bottom);
    const float smallLine = GhUiLineHeight(GH_TYPE_SMALL);
    GhUiTextDraw(msg.title, GH_TYPE_TITLE, GhUiCutTop(words, GhUiLineHeight(GH_TYPE_TITLE) * 1.20f), GH_ROLE_TEXT);
    words.top += 8.f * s;
    words.top += GhUiParagraph(msg.text, GH_TYPE_SMALL, words, GH_ROLE_TEXT_DIM);
    if (msg.mark == Mark::Check) {
        const std::wstring receipt(view.receipt.begin(), view.receipt.end());
        const auto label = L"Receipt  " + receipt;
        words.top += 12.f * s;
        GhUiTextDraw(label.c_str(), GH_TYPE_KEY, words, GH_ROLE_ACCENT, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    }
    const float buttonTop = card.bottom + 16.f * s, buttonH = 90.f * s, gap = 12.f * s;
    const float buttonW = (right - left - (menu.count - 1) * gap) / menu.count;
    const Action focus = menu.Move(selected, 0);
    for (int i = 0; i < menu.count; ++i) {
        const auto action = menu.actions[i];
        const bool current = focus == action;
        const float x = left + i * (buttonW + gap);
        const auto rect = D2D1::RectF(x, buttonTop, x + buttonW, buttonTop + buttonH);
        GhUiFocusPaint motion(ghuimotion::Part::Choice, 910 + unsigned(action), rect, current);
        GhUiRowBg(rect, current, true);
        const wchar_t* label = action == Action::Send ? msg.send : action == Action::Sharing ? L"Sharing settings" : L"Export ZIP";
        GhUiTextDraw(label, GH_TYPE_ITEM, GhUiInset(rect, 10.f * s, 0.f), GhUiRowTextRole(current), DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    auto foot = D2D1::RectF(left, buttonTop + buttonH + 15.f * s, right, body.bottom);
    if (localStatus && *localStatus)
        GhUiTextDraw(localStatus, GH_TYPE_SMALL, GhUiCutTop(foot, smallLine * 1.15f), GH_ROLE_TEXT_ON_BG);
    GhUiParagraph(L"Shares the build, known title, error codes and available loader events. Raw logs stay on this console. Private reports expire after three days.",
                  GH_TYPE_SMALL, foot, GH_ROLE_TEXT_DIM_ON_BG);
    GhUiRevealMenu(ghuimotion::MenuPage::Reports);
}
