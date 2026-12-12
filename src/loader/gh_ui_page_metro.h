// Native tile dashboard. The reference layout is composed from existing Nexia
// actions; the theme illustrations are drawn from original vector geometry.
#pragma once
#include "gh_ui_dashboard_art.h"
#include <cmath>

namespace ghmetro {
enum class Type { Tab, Tile, Feature, Detail, Brand, Hint, CurrentTab };
constexpr unsigned white = 0xFFFFFF;
inline unsigned Color(int role) { return GhThemeCurrent().color[role]; }
inline unsigned Mix(unsigned a, unsigned b, unsigned percent)
{
    auto component = [&](int shift) { return ((((a>>shift)&255)*(100-percent) + ((b>>shift)&255)*percent)/100)<<shift; };
    return component(16)|component(8)|component(0);
}

inline D2D1_RECT_F Rect(GhMetroRect r) { return D2D1::RectF(r.l,r.t,r.r,r.b); }
inline GhMetroFrame Frame(GhMetroHub hub = GhMetroHub::Home)
{
    const auto r = GhUiSafe();
    return GhMetroArrange({r.left,r.top,r.right,r.bottom}, g_ghUi.textScale, hub);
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
inline void Summary(const wchar_t* copy, const D2D1_RECT_F& box, unsigned color = 0xCCE7EB)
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
    Text(ui.dashboardSummaryFirst.c_str(),Type::Detail,D2D1::RectF(box.left,box.top,box.right,mid),color);
    Text(ui.dashboardSummaryRest.c_str(),Type::Detail,D2D1::RectF(box.left,mid,box.right,box.bottom),color);
}

// The selection edge, chrome and subtler tile surfaces all come from the active
// theme. A single reusable diagonal sheen gives the mosaic a glass finish.
inline void Panel(const D2D1_RECT_F& rect, unsigned tone, float unit)
{
    // Bake opaque endpoints. Some WIC render targets treat transparent
    // gradient stops as opaque white; the console and host must agree.
    auto& surfaces = g_ghUi.dashboardSurfaces;
    auto found = std::find_if(surfaces.begin(),surfaces.end(),[&](const auto& item) { return item.first == tone; });
    if (found == surfaces.end()) {
        GhCom<ID2D1LinearGradientBrush> brush;
        D2D1_GRADIENT_STOP stops[] = {{0,D2D1::ColorF(Mix(tone,white,8))},
                                      {1,D2D1::ColorF(Mix(tone,Color(GH_ROLE_BG),35))}};
        GhCom<ID2D1GradientStopCollection> palette;
        if (SUCCEEDED(g_ghUi.dc->CreateGradientStopCollection(stops,2,palette.put())))
            g_ghUi.dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
                D2D1::Point2F(),D2D1::Point2F(1,1)),palette.get(),brush.put());
        surfaces.emplace_back(tone,std::move(brush));
        found = surfaces.end()-1;
    }
    auto* gloss = found->second.get();
    if (gloss) {
        gloss->SetStartPoint(D2D1::Point2F(rect.left,rect.top));
        gloss->SetEndPoint(D2D1::Point2F(rect.right,rect.bottom));
        g_ghUi.dc->FillRectangle(rect,gloss);
    } else Fill(rect,tone);
    Stroke(GhUiInset(rect,.6f*unit,.6f*unit),Mix(tone,white,14),unit);
}
inline void Focus(const D2D1_RECT_F& rect, float unit)
{
    Stroke(GhUiInset(rect,1.6f*unit,1.6f*unit),Color(GH_ROLE_TEXT_ON_SEL),3.f*unit);
    Stroke(GhUiInset(rect,4.3f*unit,4.3f*unit),Color(GH_ROLE_ACCENT),2.f*unit);
}

struct Face {
    const wchar_t* label;
    GhMetroGlyph glyph;
    unsigned tint;
};
inline Face TileFace(GhDashboardAction a)
{
    using enum GhDashboardAction;
    switch (a) {
    case Library:     return {L"My games", GhMetroGlyph::Library, 20};
    case Recent:      return {L"Last played", GhMetroGlyph::Recent, 10};
    case Available:   return {L"Ready to install", GhMetroGlyph::Downloads, 18};
    case Installed:   return {L"Installed", GhMetroGlyph::Installed, 25};
    case Updates:     return {L"Updates", GhMetroGlyph::Packages, 13};
    case Tools:       return {L"Console tools", GhMetroGlyph::Sliders, 11};
    case Settings:    return {L"Settings", GhMetroGlyph::Settings, 19};
    case Store:       return {L"Store", GhMetroGlyph::Store, 23};
    case Search:      return {L"Search", GhMetroGlyph::Search, 7};
    case Diagnostics: return {L"Diagnostics", GhMetroGlyph::Diagnostics, 8};
    case Manage:      return {L"Manage", GhMetroGlyph::Manage, 22};
    default:          return {L"", GhMetroGlyph::Home, 8};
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
// The 96 px icon is suitable for small tiles. Draw the wide System feature's
// larger gear as a cached D2D path so its teeth and inner ring stay crisp.
inline void SystemGear(float x, float y, float size, float unit, unsigned tone)
{
    auto* dc = g_ghUi.dc;
    auto& gear = g_ghUi.dashboardGear;
    if (!gear) {
        GhCom<ID2D1Factory> factory;
        GhCom<ID2D1GeometrySink> sink;
        dc->GetFactory(factory.put());
        if (!factory || FAILED(factory->CreatePathGeometry(gear.put())) || FAILED(gear->Open(sink.put()))) return;
        constexpr float radii[] = {.78f,.78f,1.f,1.f,.78f};
        constexpr float steps[] = {-.5f,-.32f,-.21f,.21f,.32f};
        for (int tooth=0;tooth<9;++tooth) {
            for (int k=0;k<5;++k) {
                const float angle = (tooth+steps[k])*6.2831853f/9.f;
                const auto point = D2D1::Point2F(radii[k]*std::cos(angle),radii[k]*std::sin(angle));
                if (tooth==0 && k==0) sink->BeginFigure(point,D2D1_FIGURE_BEGIN_FILLED);
                else sink->AddLine(point);
            }
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) { gear.reset(); return; }
    }
    D2D1_MATRIX_3X2_F saved;
    dc->GetTransform(&saved);
    const auto scale = D2D1::Matrix3x2F::Scale(size*.38f,size*.38f);
    const auto move = D2D1::Matrix3x2F::Translation(x,y);
    dc->SetTransform(scale*move*saved);
    if (auto* brush = Brush(Color(GH_ROLE_TEXT_ON_SEL))) dc->FillGeometry(gear.get(),brush);
    dc->SetTransform(saved);
    const auto hub = D2D1::Ellipse(D2D1::Point2F(x,y),size*.162f,size*.162f);
    if (auto* brush = Brush(Mix(tone,Color(GH_ROLE_BG),24))) dc->FillEllipse(hub,brush);
    if (auto* brush = Brush(Color(GH_ROLE_ACCENT),.85f))
        dc->DrawEllipse(hub,brush,2.f*unit);
}

// Steam banners can be just a backdrop. Keep the 2:3 box art intact beside
// the caption, including while a banner is still arriving. Loading one image
// never stretches the other or moves the label.
inline bool GameArt(D2D1_RECT_F& caption, uint32_t app, float unit)
{
    if (!app) return false;
    auto jacket = GhUiCutLeft(caption,(std::min)(GhUiW(caption)*.32f,GhUiH(caption)*2.f/3.f));
    const bool cover = GhUiArtDraw(jacket,app,GH_ART_COVER);
    const bool banner = GhUiArtDraw(caption,app,GH_ART_HERO);
    if (!cover) {
        const float edge = (std::min)(GhUiW(jacket),GhUiH(jacket))*.65f;
        GhMetroTileGlyph(GhUiCenterBox(jacket,edge,edge),GhMetroGlyph::Library);
    }
    Fill(D2D1::RectF(jacket.right-unit,jacket.top,jacket.right,jacket.bottom),0x071521,.6f);
    return banner || cover;
}

inline void Tile(const GhDashboardPageContext& vm, const GhMetroFrame& f, const GhMetroTile& tile, bool active = true)
{
    using enum GhDashboardAction;
    const auto r = Rect(f.Tile(tile));
    const auto face = TileFace(tile.action);
    const float s = f.unit, fs = g_ghUi.textScale*s;
    const bool selected = active && !vm.onShelf && vm.metro->Focus() == tile.action;
    GhUiFocusPaint anim(ghuimotion::Part::Home, unsigned(tile.action), r, selected, active);
    const auto tone = Mix(Color(GH_ROLE_SELECTION),Color(GH_ROLE_ACCENT),face.tint);
    Panel(r,tone,s);
    const float pad = (tile.feature ? 21.f : 16.f)*s;
    if (tile.feature) {
        const bool recent = tile.action==Recent;
        auto caption = r;
        const bool art = recent && active && GameArt(caption,vm.recentApp,s);
        const float detailH = (recent ? 63.f : 36.f)*fs, titleH = 56.f*fs;
        const float textTop = r.bottom - titleH - detailH - 16.f*s;
        if (!art && !(recent && active && vm.recentApp)) GhMetroFeatureArt(r,tile.action==Library,textTop);
        Caption(caption,textTop,art);
        const std::wstring detail = recent ? L"" :
            tile.action==Library ? GhDashboardLibraryStatus(vm.installed) :
            vm.libraryStatus ? std::wstring(vm.libraryStatus) :
            (vm.available > 0 ? std::to_wstring(vm.available) + (vm.available==1 ? L" game available" : L" games available")
                              : L"Owned games");
        Text(recent ? vm.recentName : face.label,Type::Feature,
             D2D1::RectF(caption.left+pad,textTop,r.right-pad,textTop+titleH),white);
        const auto detailBox = D2D1::RectF(caption.left+pad,textTop+titleH,r.right-pad,r.bottom-6.f*s);
        if (recent) Summary(vm.recentDetail,detailBox);
        else Text(detail.c_str(),Type::Detail,detailBox,0xCCE7EB);
    } else if (tile.action == Settings && tile.h > 1) {
        const float size = (std::min)(GhUiH(r)*.60f,GhUiW(r)*.36f);
        const float x = r.right-GhUiW(r)*.30f, y = r.top+GhUiH(r)*.38f;
        g_ghUi.dc->PushAxisAlignedClip(r,D2D1_ANTIALIAS_MODE_ALIASED);
        if (auto* edge = Brush(Color(GH_ROLE_TEXT_ON_SEL),.14f)) {
            for (float k : {.69f,.93f,1.14f})
                g_ghUi.dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x,y),k*size,k*size),edge,1.5f*s);
        }
        SystemGear(x,y,size,s,tone);
        g_ghUi.dc->PopAxisAlignedClip();
        const auto label = D2D1::RectF(r.left+22.f*s,r.bottom-115.f*fs,r.right-22.f*s,r.bottom-56.f*fs);
        Text(face.label,Type::Feature,label,Color(GH_ROLE_TEXT_ON_SEL));
        Text(L"Appearance and controls",Type::Detail,D2D1::RectF(label.left,label.bottom,
            label.right,r.bottom-16.f*s),Color(GH_ROLE_TEXT_ON_SEL));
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
             D2D1::RectF(labelLeft,labelTop,r.right-pad,labelTop+labelH),Color(GH_ROLE_TEXT_ON_SEL));
        if (updates) {
            const auto status = GhDashboardPackagesStatus(vm.updates);
            Text(status.c_str(),Type::Detail,D2D1::RectF(labelLeft,labelTop+labelH,r.right-pad,r.bottom-5.f*s),Color(GH_ROLE_TEXT_ON_SEL));
        }
    }
    if (selected) Focus(r,s);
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
    Text(label, Type::Hint, D2D1::RectF(x, bar.top, x + labelWidth * fontScale, bar.bottom), Color(GH_ROLE_TEXT_ON_BG));
    x += (labelWidth + 27.f) * fontScale;
}

// Model geometry is also the click target. Offset only the travelling board;
// the tab headings, safe margins and neighboring-hub hit area are stationary.
inline GhMetroFrame PointerFrame(const GhMetroMenu& menu)
{
    static ghuimotion::HubSlide slide;
    auto f = Frame(menu.Hub());
    if (menu.Shelf()) f.ReserveShelf();
    const uint64_t now = g_ghUiMotionClockPin >= 0 ? uint64_t(g_ghUiMotionClockPin) : GetTickCount64();
    const float offset = slide.Offset(menu.Revision(),int(menu.Hub()),now,
                                      g_ghUiInteractive && g_ghUiMotionEnabled);
    f.Slide(offset);
    return f;
}

inline void PaintBoard(const GhDashboardPageContext& vm, const GhMetroBoard& tiles,
                       const GhMetroFrame& frame, D2D1_RECT_F clip, bool active)
{
    g_ghUi.dc->PushAxisAlignedClip(clip,D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i=0; i<tiles.count; ++i) {
        const auto rect=frame.Tile(tiles.tiles[i]);
        if (rect.r>clip.left && rect.l<clip.right)
            Tile(vm,frame,tiles.tiles[i],active);
    }
    g_ghUi.dc->PopAxisAlignedClip();
}

inline void Shelf(const GhDashboardPageContext& vm,const GhMetroFrame& f)
{
    const float s=f.unit, fs=s*g_ghUi.textScale;
    if (s<=0) return;
    const auto area=Rect(f.shelf);
    const int selected=vm.shelfSelection, start=ghhome::PageStart(selected);
    const bool active=vm.onShelf, favorites=vm.showingPins;
    if (vm.shelfCount==0) {
        Panel(area,Color(GH_ROLE_PANEL),s);
        Text(favorites ? L"My pins   ·   Press A to choose games, tools or Workshop loadouts"
                       : L"Quick Play   ·   Your recent games will appear here",
             Type::Tile,GhUiInset(area,18.f*s,0),Color(GH_ROLE_TEXT));
        if (active) Focus(area,s);
        return;
    }
    for (int i=start; i<vm.shelfCount && i<start+ghhome::CardsPerPage; ++i) {
        const auto& card=vm.shelf[i-start];
        const auto r=Rect(f.Card(i-start));
        const bool focused = active && selected==i;
        GhUiFocusPaint motion(ghuimotion::Part::Home,64+i,r,focused);
        Panel(r,Color(GH_ROLE_PANEL_ALT),s);
        auto caption = r;
        GameArt(caption,card.app,s);
        const float height = (std::min)(GhUiH(r)*.48f,41.f*fs);
        if (!card.app) {
            auto icon=r; icon.bottom-=height;
            const float edge = (std::min)(GhUiH(icon)*.75f,60.f*s);
            GhMetroTileGlyph(GhUiCenterBox(icon,edge,edge),card.glyph);
        }
        const auto label=D2D1::RectF(caption.left,r.bottom-height,r.right,r.bottom);
        Fill(label,Color(focused ? GH_ROLE_SELECTION : GH_ROLE_PANEL),.94f);
        Text(card.label,Type::Detail,GhUiInset(label,11.f*s,0),Color(focused ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT));
        if (!favorites && card.pinned) Fill(D2D1::RectF(r.left,r.top,r.left+60.f*s,r.top+6.f*s),Color(GH_ROLE_ACCENT));
        if (focused) Focus(r,s);
    }
    if (vm.shelfCount>ghhome::CardsPerPage) {
        const auto count=std::to_wstring(selected+1)+L" / "+std::to_wstring(vm.shelfCount);
        Text(count.c_str(),Type::Detail,Rect(f.footer),Color(GH_ROLE_TEXT_ON_BG),DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
}

inline void Page(const GhDashboardPageContext& vm)
{
    const auto f = Frame(vm.metro->Hub());
    const float s = f.unit, fs = s*g_ghUi.textScale;
    if (s<=0.f || !g_ghUi.dc || !g_ghUi.dw) return;
    constexpr const wchar_t* pages[GhMetroHubCount] = {L"Home",L"System"};
    GhUiBeginMotionFrame(pages[int(vm.metro->Hub())]);
    PrepareType(fs);
    GhMetroBackdrop(GhUiScreen());
    const auto brand = Rect(f.brand);
    const float cy = (brand.top+brand.bottom)*.5f;
    const float end = brand.right-47.f*s;
    // Nexia's N is built from the same three strokes as its app tile.
    const auto mark = D2D1::RectF(end+9.f*s,cy-19.f*s,brand.right,cy+19.f*s);
    Fill(mark,Color(GH_ROLE_SELECTION));
    if (auto* b=Brush(Color(GH_ROLE_ACCENT))) {
        const float a=mark.left+10.f*s, z=mark.right-10.f*s, hi=mark.top+9.f*s, lo=mark.bottom-9.f*s;
        const auto line=[&](float x,float y,float x2,float y2) {
            g_ghUi.dc->DrawLine(D2D1::Point2F(x,y),D2D1::Point2F(x2,y2),b,3.f*s);
        };
        line(a,lo,a,hi); line(a,hi,z,lo); line(z,lo,z,hi);
    }
    Text(L"nexia pc",Type::Brand,D2D1::RectF(brand.left,brand.top,end-5.f*s,brand.bottom),Color(GH_ROLE_TEXT_ON_BG),DWRITE_TEXT_ALIGNMENT_TRAILING);
    constexpr const wchar_t* names[GhMetroHubCount] = {L"home",L"system"};
    for (int i=0;i<GhMetroHubCount;++i) {
        const auto r=Rect(f.tabs[i]);
        const bool active=i==int(vm.metro->Hub());
        GhUiFocusPaint anim(ghuimotion::Part::Home, 32+i, r, active && vm.metro->OnTabs());
        Text(names[i],active ? Type::CurrentTab : Type::Tab,r,Color(active ? GH_ROLE_TEXT_ON_BG : GH_ROLE_TEXT_DIM_ON_BG));
        if (active)
            Fill(D2D1::RectF(r.left,r.bottom-6.f*s,r.left+45.f*s,r.bottom-2.f*s),Color(GH_ROLE_ACCENT));
    }
    const auto active = PointerFrame(*vm.metro);
    const auto clip = Rect(f.clip);
    auto neighbor = *vm.metro;
    neighbor.StepHub(f.peekDirection);
    auto frame = active;
    frame.Slide(float(f.peekDirection));
    if (frame.board.r > clip.left && frame.board.l < clip.right) {
        // Dim the neighboring page as it leaves focus, without requesting
        // store metadata, game art or any network work for the preview.
        PaintBoard(vm,neighbor.Board(),frame,clip,false);
        const auto dim = D2D1::RectF((std::max)(clip.left,frame.board.l),f.board.t,
                                    (std::min)(clip.right,frame.board.r),f.board.b);
        Fill(dim,Color(GH_ROLE_BG),.44f);
    }
    PaintBoard(vm,vm.metro->Board(),active,clip,true);
    if (vm.metro->Shelf()) {
        g_ghUi.dc->PushAxisAlignedClip(GhUiSafe(),D2D1_ANTIALIAS_MODE_ALIASED);
        Shelf(vm,active);
        g_ghUi.dc->PopAxisAlignedClip();
    }
    if (active.atRest) {
        const auto peek = Rect(f.peek);
        const float cx = (peek.left+peek.right)*.5f, cy=(peek.top+peek.bottom)*.5f;
        GhUiFocusPaint hover(ghuimotion::Part::Tab,120,peek,false);
        if (auto* b = Brush(Color(GH_ROLE_BG),.83f))
            g_ghUi.dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx,cy),20.f*s,20.f*s),b);
        if (auto* b = Brush(Color(GH_ROLE_TEXT_ON_BG),.94f)) {
            const float tip = f.peekDirection*5.f*s;
            g_ghUi.dc->DrawLine(D2D1::Point2F(cx-tip,cy-10*s),D2D1::Point2F(cx+tip,cy),b,2.4f*s);
            g_ghUi.dc->DrawLine(D2D1::Point2F(cx+tip,cy),D2D1::Point2F(cx-tip,cy+10*s),b,2.4f*s);
        }
    }

    const auto bar = Rect(f.footer);
    float x = bar.left;
    if (vm.onShelf) {
        Hint(x,bar,fs,L"A",vm.showingPins || !vm.shelfCount ? L"Open" : L"Play",0x197342,88.f);
        Hint(x,bar,fs,L"B",L"Back",0x8E3F3E,85.f);
        if (vm.showingPins || vm.shelfCount)
            Hint(x,bar,fs,L"X",vm.showingPins ? L"Quick Play" : L"Pin / unpin",0x216195,165.f);
        Hint(x,bar,fs,L"Y",vm.showingPins ? L"Edit pins" : L"My pins",0x83590E,145.f);
        return;
    }
    Hint(x, bar, fs, L"A", L"Select", 0x197342, 85.f);
    if (vm.metro->Shelf() && !vm.metro->OnTabs()) {
        Hint(x,bar,fs,L"X",L"Quick Play",0x216195,147.f);
        Hint(x,bar,fs,L"Y",L"My pins",0x83590E,122.f);
    }
    if (vm.metro->OnTabs() || vm.metro->Hub() != GhMetroHub::Home)
        Hint(x, bar, fs, L"B", L"Back", 0x8E3F3E, 85.f);
    Hint(x, bar, fs, f.peekDirection>0 ? L"▶" : L"◀", L"Switch at edge", 0x395B70, 210.f);
    Hint(x, bar, fs, f.peekDirection>0 ? L"RB" : L"LB", f.peekDirection>0 ? L"System" : L"Home", 0x395B70, 105.f);
}
} // namespace ghmetro

inline void GhMetroPage(const GhDashboardPageContext& vm) { ghmetro::Page(vm); }
