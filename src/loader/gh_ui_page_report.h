// Native receipt card and controller actions, also rendered by the host preview.
#pragma once
#include "gh_crash_report_controls.h"
#include "gh_ui_layout.h"

inline void GhUiReportMark(ghreportui::Mark mark, D2D1_POINT_2F center, float radius)
{
    auto* ink = GhUiBrush(mark == ghreportui::Mark::Warning ? GH_ROLE_WARN : GH_ROLE_ACCENT);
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

inline void GhUiPageCrashReport(const ghcollect::DeliveryView& view, ghreportui::Action selected,
                                bool exportEnabled, const wchar_t* localStatus = nullptr)
{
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
    GhUiReportMark(msg.mark, D2D1::Point2F((icon.left + icon.right) * .5f, (icon.top + icon.bottom) * .5f), 53.f * s);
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
}
