#pragma once
#include "gh_ui_guide.h"
#include "gh_quick_performance.h"

static constexpr UINT kQuickPanelW = 460, kQuickPanelH = 362;
static constexpr UINT kQuickHudW = 436, kQuickHudH = 137;
static constexpr UINT kQuickNoticeW = 490, kQuickNoticeH = 46;
struct QuickPanelState {
    int selection, look, volume;
    bool hud;
    bool operator==(const QuickPanelState&) const = default;
};
struct QuickPaint {
    ID2D1RenderTarget* rt;
    GhCom<ID2D1SolidColorBrush> brush;
    QuickPaint(ID2D1RenderTarget* target, UINT w, UINT h) : rt(target) {
        rt->CreateSolidColorBrush(GhUiColorOf(GhThemeCurrent(), GH_ROLE_TEXT), brush.put());
        if (brush) Fill(GH_ROLE_PANEL,0,0,float(w),float(h));
    }
    void Color(int role) { brush->SetColor(GhUiColorOf(GhThemeCurrent(), role)); }
    void Fill(int role, float x, float y, float r, float b) {
        Color(role);
        rt->FillRectangle(D2D1::RectF(x,y,r,b), brush.get());
    }
    void Text(const std::wstring& text, int type, int role, float x, float y, float r, float b,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        auto* fmt = GhUiFormat(type);
        if (!fmt) return;
        fmt->SetTextAlignment(align);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        Color(role);
        rt->DrawText(text.c_str(), UINT32(text.size()), fmt, D2D1::RectF(x,y,r,b), brush.get(),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
};

inline bool GhUiQuickPanel(ID2D1RenderTarget* rt, const QuickPanelState& model)
{
    QuickPaint p(rt,kQuickPanelW,kQuickPanelH);
    if (!p.brush) return false;
    p.Fill(GH_ROLE_ACCENT,0,0,132,4);
    p.Text(L"Quick settings",GH_TYPE_ITEM,GH_ROLE_TEXT,18,7,kQuickPanelW-18,60);
    constexpr const wchar_t* labels[]{L"Look speed", L"Game mixer", L"Performance", L"Downloads"};
    const std::wstring values[]{model.look < 0 ? L"In game" : std::to_wstring(model.look)+L"%",
        std::to_wstring(model.volume)+L"%", model.hud ? L"On" : L"Off", L"Open"};
    for (int i=0;i<4;++i) {
        const float y = 64.f + 51.f * i;
        const bool selected = i == model.selection;
        p.Fill(GhUiGuideTileRole(selected),12,y,kQuickPanelW-12,y+47);
        if (selected) p.Fill(GH_ROLE_ACCENT,12,y,17,y+47);
        const int ink = GhUiRowTextRole(selected,GH_ROLE_TEXT);
        p.Text(labels[i],GH_TYPE_SMALL,ink,23,y,275,y+47);
        p.Text(values[i],GH_TYPE_SMALL,ink,277,y,kQuickPanelW-25,y+47,DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    const wchar_t* help[] = {model.look < 0 ? L"Use the game’s native look settings." : L"Changes the active controller profile.",
        L"DirectSound and 32-bit waveOut.",L"FPS, frame times and app memory.",L"Open the in-game install queue."};
    p.Text(help[model.selection],GH_TYPE_SMALL,GH_ROLE_TEXT_DIM,19,269,kQuickPanelW-16,311);
    p.Fill(GH_ROLE_PANEL_ALT,0,314,kQuickPanelW,kQuickPanelH);
    p.Text(model.selection < 2 ? L"← →  Adjust       B  Back" : L"A  Select       B  Back",
           GH_TYPE_SMALL,GH_ROLE_TEXT,18,314,kQuickPanelW-15,kQuickPanelH);
    return true;
}

inline bool GhUiQuickHud(ID2D1RenderTarget* rt, const ghquick::Measurement& m, uint64_t used, uint64_t limit)
{
    QuickPaint p(rt,kQuickHudW,kQuickHudH);
    if (!p.brush) return false;
    wchar_t frame[96] = L"Waiting for guest frames";
    if (m.cadence) swprintf(frame,std::size(frame),L"%.1f FPS    %.1f ms    ·    p95 %.1f ms",
        m.cadence->framesPerSecond, double(m.historyUs.back())/1000., double(m.cadence->p95IntervalUs)/1000.);
    p.Text(frame,GH_TYPE_SMALL,GH_ROLE_TEXT,12,1,kQuickHudW-9,36);
    // Each bar is one guest frame. The grid is 16.7 and 33.3 ms, the
    // top is 50 ms and taller spikes are shown at the top in warning color.
    constexpr float bottom=84.f, height=44.f;
    for (int i=1;i<=2;++i) {
        const float y=bottom-i*height/3.f;
        p.Fill(GH_ROLE_EDGE,12,y,kQuickHudW-12,y+1.f);
    }
    for (size_t i=0;i<m.historyUs.size();++i) {
        const auto us = m.historyUs[i];
        if (!us) continue;
        const float x=12.f+float(i)*(kQuickHudW-24.f)/m.historyUs.size();
        p.Fill(us>50000 ? GH_ROLE_WARN : GH_ROLE_ACCENT,x,bottom-(std::min)(float(us)/50000.f,1.f)*height,x+5.f,bottom);
    }
    std::wstring memory = used ? L"App "+std::to_wstring(used >> 20)+L" MiB" : L"App memory unavailable";
    if (used && limit) memory += L"    ·    Free "+std::to_wstring((limit > used ? limit-used : 0) >> 20)+L" MiB";
    p.Text(memory,GH_TYPE_SMALL,GH_ROLE_TEXT_DIM,12,89,kQuickHudW-9,kQuickHudH-4);
    return true;
}
