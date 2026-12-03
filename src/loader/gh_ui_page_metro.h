// Native tile dashboard. The reference layout is composed from existing Nexia
// actions; the theme illustrations are drawn from original vector geometry.
#pragma once
#include "gh_ui_dashboard_art.h"

namespace ghmetro {
enum class Type { Tab, Tile, Feature, Detail, Brand, Hint, CurrentTab };
constexpr unsigned ink = 0x163549, softInk = 0x3A5C70, white = 0xFFFFFF;

inline D2D1_RECT_F Rect(GhMetroRect r) { return D2D1::RectF(r.l,r.t,r.r,r.b); }
inline GhMetroFrame Frame()
{
    const auto r = GhUiSafe();
    return GhMetroArrange({r.left,r.top,r.right,r.bottom}, g_ghUi.textScale);
}

inline ID2D1SolidColorBrush* Brush(unsigned rgb, float opacity = 1.f)
{
    auto& brush = g_ghUi.dashboardInk;
    if (!brush && FAILED(g_ghUi.dc->CreateSolidColorBrush(D2D1::ColorF(rgb), brush.put())))
        return nullptr;
    brush->SetColor(D2D1::ColorF(rgb,opacity));
    return brush.get();
}
inline void Fill(const D2D1_RECT_F& r, unsigned rgb, float opacity = 1.f)
{
    if (auto* b = Brush(rgb,opacity)) g_ghUi.dc->FillRectangle(r,b);
}
inline void Stroke(const D2D1_RECT_F& r, unsigned rgb, float width)
{
    if (auto* b = Brush(rgb)) g_ghUi.dc->DrawRectangle(r,b,width);
}

inline void PrepareType(float scale)
{
    if (g_ghUi.dashboardFontScale == scale) return;
    // The hub pivots use the lighter face of the current console font.
    constexpr float sizes[] = {53.f,30.f,43.f,25.f,30.f,26.f,53.f};
    constexpr DWRITE_FONT_WEIGHT weights[] = {DWRITE_FONT_WEIGHT_LIGHT,DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_WEIGHT_SEMI_LIGHT,DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_WEIGHT_SEMI_BOLD,
        DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_WEIGHT_NORMAL};
    for (int i=0;i<7;++i) {
        auto& fmt = g_ghUi.dashboardFormats[i];
        if (FAILED(g_ghUi.dw->CreateTextFormat(g_ghUi.sysFamily.c_str(), nullptr, weights[i],
                DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,sizes[i]*scale,L"en-US",fmt.put()))) continue;
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        GhCom<IDWriteInlineObject> ellipsis;
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
        if (SUCCEEDED(g_ghUi.dw->CreateEllipsisTrimmingSign(fmt.get(),ellipsis.put())))
            fmt->SetTrimming(&trim,ellipsis.get());
    }
    g_ghUi.dashboardSummaryWidth = 0.f;
    g_ghUi.dashboardFontScale = scale;
}
inline void Text(const wchar_t* label, Type type, D2D1_RECT_F r, unsigned color,
                 DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING)
{
    if (!label || !*label || r.left>=r.right || r.top>=r.bottom) return;
    auto* fmt = g_ghUi.dashboardFormats[int(type)].get();
    auto* brush = Brush(color);
    if (!fmt || !brush) return;
    fmt->SetTextAlignment(align);
    g_ghUi.dc->PushAxisAlignedClip(r,D2D1_ANTIALIAS_MODE_ALIASED);
    g_ghUi.dc->DrawText(label,UINT32(wcslen(label)),fmt,r,brush,D2D1_DRAW_TEXT_OPTIONS_CLIP);
    g_ghUi.dc->PopAxisAlignedClip();
}

// DirectWrite trims a no-wrap line reliably, including on the off-console
// renderer. Measure the first wrap once and feed the remaining text to the
// second line, whose trimming sign stays wholly inside the tile.
inline void Summary(const wchar_t* copy, const D2D1_RECT_F& box)
{
    if (!copy || !*copy || box.left >= box.right || box.top >= box.bottom) return;
    auto& ui = g_ghUi;
    auto* format = ui.dashboardFormats[int(Type::Detail)].get();
    if (!format) return;
    const float width = GhUiW(box);
    if (ui.dashboardSummaryText != copy || ui.dashboardSummaryWidth != width) {
        ui.dashboardSummaryText = copy;
        ui.dashboardSummaryWidth = width;
        ui.dashboardSummaryFirst = copy;
        ui.dashboardSummaryRest.clear();
        GhCom<IDWriteTextLayout> measure;
        if (SUCCEEDED(ui.dw->CreateTextLayout(copy,UINT32(ui.dashboardSummaryText.size()),
                                              format,width,65535.f,measure.put()))) {
            measure->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            UINT32 count = 0;
            measure->GetLineMetrics(nullptr,0,&count);
            if (count > 1) {
                std::vector<DWRITE_LINE_METRICS> lines(count);
                if (SUCCEEDED(measure->GetLineMetrics(lines.data(),count,&count))) {
                    const auto& first = lines.front();
                    ui.dashboardSummaryFirst.assign(copy,first.length-first.trailingWhitespaceLength);
                    ui.dashboardSummaryRest = ui.dashboardSummaryText.substr(first.length);
                }
            }
        }
    }
    const float mid = (box.top+box.bottom)*.5f;
    Text(ui.dashboardSummaryFirst.c_str(),Type::Detail,D2D1::RectF(box.left,box.top,box.right,mid),0xCCE7EB);
    Text(ui.dashboardSummaryRest.c_str(),Type::Detail,D2D1::RectF(box.left,mid,box.right,box.bottom),0xCCE7EB);
}

struct Face {
    const wchar_t* label;
    GhMetroGlyph glyph;
    unsigned color;
};
inline Face TileFace(GhDashboardAction a)
{
    using enum GhDashboardAction;
    switch (a) {
    case Library:     return {L"My games", GhMetroGlyph::Library, 0x155C78};
    case Recent:      return {L"Last played", GhMetroGlyph::Recent, 0x204657};
    case Available:   return {L"Ready to install", GhMetroGlyph::Downloads, 0x177B2C};
    case Installed:   return {L"Installed", GhMetroGlyph::Installed, 0x147C2C};
    case Updates:     return {L"Updates", GhMetroGlyph::Packages, 0x117D30};
    case Settings:    return {L"Settings", GhMetroGlyph::Settings, 0x167F37};
    case Search:      return {L"Search", GhMetroGlyph::Search, 0x0B8329};
    case Manage:      return {L"Manage", GhMetroGlyph::Manage, 0x0B8030};
    default:          return {L"", GhMetroGlyph::Home, 0x1D4B5D};
    }
}
inline void Caption(const D2D1_RECT_F& r, float textTop, bool gameArt)
{
    auto& gradient = g_ghUi.dashboardCaption;
    if (!gradient) {
        D2D1_GRADIENT_STOP stops[] = {
            {0.f,D2D1::ColorF(0x081D2C,0.f)},
            {.6f,D2D1::ColorF(0x081D2C,.74f)},
            {1.f,D2D1::ColorF(0x081D2C,.97f)}
        };
        GhCom<ID2D1GradientStopCollection> collection;
        if (SUCCEEDED(g_ghUi.dc->CreateGradientStopCollection(stops,3,collection.put())))
            g_ghUi.dc->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0,0), D2D1::Point2F(0,1)),
                collection.get(),gradient.put());
    }
    if (!gradient) { Fill(D2D1::RectF(r.left,textTop,r.right,r.bottom),0x0B2635,.86f); return; }
    gradient->SetStartPoint(D2D1::Point2F(r.left,r.top+(textTop-r.top)*.34f));
    gradient->SetEndPoint(D2D1::Point2F(r.left,r.bottom));
    gradient->SetOpacity(gameArt ? 1.f : .90f);
    g_ghUi.dc->FillRectangle(r,gradient.get());
}
inline void Tile(const GhDashboardPageContext& vm, const GhMetroFrame& f, const GhMetroTile& tile)
{
    using enum GhDashboardAction;
    const auto r = Rect(f.Tile(tile));
    const auto face = TileFace(tile.action);
    const float s = f.unit, fs = g_ghUi.textScale*s;
    const bool selected = vm.metro->Focus() == tile.action;
    GhUiFocusPaint anim(ghuimotion::Part::Home, unsigned(tile.action), r, selected);
    Fill(r,face.color);
    const float pad = (tile.feature ? 21.f : 16.f)*s;
    if (tile.feature) {
        const bool recent = tile.action==Recent;
        const bool art = recent && vm.recentApp &&
            (GhUiArtDraw(r,vm.recentApp,GH_ART_HERO,1.f,.48f) ||
             GhUiArtDraw(r,vm.recentApp,GH_ART_COVER,1.f,.40f));
        const float detailH = (recent ? 63.f : 36.f)*fs, titleH = 56.f*fs;
        const float textTop = r.bottom - titleH - detailH - 16.f*s;
        if (!art) GhMetroFeatureArt(r,tile.action==Library,textTop);
        Caption(r,textTop,art);
        const std::wstring detail = recent ? L"" :
            tile.action==Library ? GhDashboardLibraryStatus(vm.installed) :
            (vm.available > 0 ? std::to_wstring(vm.available) + (vm.available==1 ? L" game available" : L" games available")
                              : L"Owned games");
        Text(recent ? vm.recentName : face.label,Type::Feature,
             D2D1::RectF(r.left+pad,textTop,r.right-pad,textTop+titleH),white);
        const auto detailBox = D2D1::RectF(r.left+pad,textTop+titleH,r.right-pad,r.bottom-6.f*s);
        if (recent) Summary(vm.recentDetail,detailBox);
        else Text(detail.c_str(),Type::Detail,detailBox,0xCCE7EB);
    } else {
        const bool updates = tile.action == Updates;
        const float labelH = 46.f*fs;
        const float detailH = updates ? 34.f*fs : 0.f;
        const float labelTop = r.bottom - labelH - detailH - 6.f*s;
        const float labelLeft = updates ? r.left+GhUiW(r)*.27f : r.left+pad;
        const auto iconArea = updates ? D2D1::RectF(r.left+pad,r.top+pad,labelLeft-pad,r.bottom-pad)
            : D2D1::RectF(r.left+pad,r.top+13.f*s,r.right-pad,labelTop-2.f*s);
        if (iconArea.bottom > iconArea.top+12.f*s) {
            const float edge = (std::min)({GhUiW(iconArea),GhUiH(iconArea),108.f*s});
            const float x = (iconArea.left+iconArea.right-edge)*.5f;
            const float y = (iconArea.top+iconArea.bottom-edge)*.5f;
            GhMetroTileGlyph(D2D1::RectF(x,y,x+edge,y+edge),face.glyph);
        }
        Text(tile.action == Available ? L"To install" : face.label,Type::Tile,
             D2D1::RectF(labelLeft,labelTop,r.right-pad,labelTop+labelH),white);
        if (updates) {
            const auto status = GhDashboardPackagesStatus(vm.updates);
            Text(status.c_str(),Type::Detail,D2D1::RectF(labelLeft,labelTop+labelH,r.right-pad,r.bottom-5.f*s),0xE5F3E9);
        }
    }
    if (selected) {
        Stroke(GhUiInset(r,1.9f*s,1.9f*s),white,3.8f*s);
        Stroke(GhUiInset(r,5.f*s,5.f*s),0xC7F55C,2.f*s);
    }
}
inline void Hint(float& x, const D2D1_RECT_F& bar, float fontScale, const wchar_t* key,
                 const wchar_t* label, unsigned color, float labelWidth)
{
    const float y = (bar.top + bar.bottom) * .5f;
    const float height = 33.f * fontScale;
    const float width = wcslen(key) > 1 ? height * 2.7f : height;
    const auto badge = D2D1::RectF(x, y - height * .5f, x + width, y + height * .5f);
    if (auto* brush = Brush(color)) {
        g_ghUi.dc->FillRoundedRectangle(D2D1::RoundedRect(badge, height * .48f, height * .48f), brush);
    }
    Text(key, Type::Hint, badge, white, DWRITE_TEXT_ALIGNMENT_CENTER);
    x += width + 10.f * fontScale;
    Text(label, Type::Hint, D2D1::RectF(x, bar.top, x + labelWidth * fontScale, bar.bottom), ink);
    x += (labelWidth + 27.f) * fontScale;
}

inline void Page(const GhDashboardPageContext& vm)
{
    const auto f = Frame();
    const float s = f.unit, fs = s*g_ghUi.textScale;
    if (s<=0.f || !g_ghUi.dc || !g_ghUi.dw) return;
    constexpr const wchar_t* pages[] = {L"Home", L"Games", L"System"};
    GhUiBeginMotionFrame(pages[int(vm.metro->Hub())]);
    PrepareType(fs);
    GhMetroBackdrop(GhUiScreen());
    const auto brand = Rect(f.brand);
    const float cy = (brand.top+brand.bottom)*.5f;
    const float end = brand.right-47.f*s;
    // Nexia's N is built from the same three strokes as its app tile.
    const auto mark = D2D1::RectF(end+9.f*s,cy-19.f*s,brand.right,cy+19.f*s);
    Fill(mark,0x173D4F);
    if (auto* b=Brush(0xC4EE68)) {
        const float a=mark.left+10.f*s, z=mark.right-10.f*s, hi=mark.top+9.f*s, lo=mark.bottom-9.f*s;
        const auto line=[&](float x,float y,float x2,float y2) {
            g_ghUi.dc->DrawLine(D2D1::Point2F(x,y),D2D1::Point2F(x2,y2),b,3.f*s);
        };
        line(a,lo,a,hi); line(a,hi,z,lo); line(z,lo,z,hi);
    }
    Text(L"nexia pc",Type::Brand,D2D1::RectF(brand.left,brand.top,end-5.f*s,brand.bottom),ink,DWRITE_TEXT_ALIGNMENT_TRAILING);
    constexpr const wchar_t* names[] = {L"home",L"games",L"system"};
    for (int i=0;i<3;++i) {
        const auto r=Rect(f.tabs[i]);
        const bool active=i==int(vm.metro->Hub());
        GhUiFocusPaint anim(ghuimotion::Part::Home, 32+i, r, active && vm.metro->OnTabs());
        Text(names[i],active ? Type::CurrentTab : Type::Tab,r,active ? ink : softInk);
        if (active && vm.metro->OnTabs())
            Fill(D2D1::RectF(r.left,r.bottom-6.f*s,r.left+45.f*s,r.bottom-2.f*s),0x147940);
    }
    const auto board = vm.metro->Board();
    for (int i=0;i<board.count;++i) Tile(vm,f,board.tiles[i]);

    const auto bar = Rect(f.footer);
    float x = bar.left;
    Hint(x, bar, fs, L"A", L"Select", 0x197342, 85.f);
    Hint(x, bar, fs, L"B", vm.metro->Hub() == GhMetroHub::Home ? L"Library" : L"Home", 0x8E3F3E, 110.f);
    Hint(x, bar, fs, L"LB/RB", L"Switch hub", 0x395B70, 165.f);
}
} // namespace ghmetro

inline void GhMetroPage(const GhDashboardPageContext& vm) { ghmetro::Page(vm); }
