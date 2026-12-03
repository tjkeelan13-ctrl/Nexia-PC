// Shared renderer for controller bindings. The runtime provides a single
// allowlisted art key and an already bounded description for the focused game.
#pragma once
#include "gh_ui_page_dashboard.h"
#include "gh_ui_layout.h"

struct GhBindingGame {
    const wchar_t* name;
    const wchar_t* description;
    uint32_t art;
};

inline void GhUiPageBindings(const GhUiListVM& vm, const GhBindingGame* game, bool choosingGame)
{
    if (!game || vm.count <= 0) { GhUiPageList(vm); return; }
    using namespace ghmetro;
    const auto body = GhUiPageChrome(vm.chrome);
    const float unit = Frame().unit, fs = unit * g_ghUi.textScale;
    if (unit <= 0.f || GhUiW(body) < 1.f || GhUiH(body) < 1.f) return;
    PrepareType(fs);
    const float gap = 10.f * unit, pad = 20.f * unit;
    const float split = body.left + GhUiW(body) * .57f;
    const float rowH = (std::min)(GhUiH(body), 68.f * fs);
    const int visible = (std::max)(1, int((GhUiH(body)+gap)/(rowH+gap)));
    const int start = GhUiScrollTop(vm.sel, vm.count, visible);
    GhUiRow item;
    for (int i=start; i<vm.count && i<start+visible; ++i) {
        vm.getRow(i,item);
        const float y = body.top + (i-start)*(rowH+gap);
        const auto row = D2D1::RectF(body.left,y,split-gap,y+rowH);
        const bool selected = i == vm.sel;
        GhUiFocusPaint move(ghuimotion::Part::Row,i,row,selected);
        Panel(row, Color(selected ? GH_ROLE_SELECTION : GH_ROLE_PANEL), unit);
        if (selected) Focus(row,unit);
        auto label = GhUiInset(row,pad,unit);
        if (choosingGame) {
            const float h = rowH - 8.f*unit;
            const auto cover = D2D1::RectF(row.left+4.f*unit,y+4.f*unit,row.left+4.f*unit+h*2.f/3.f,y+rowH-4.f*unit);
            if (!GhUiArtDraw(cover,item.appId,GH_ART_COVER,1.f,.35f)) GhMetroTileGlyph(cover,GhMetroGlyph::Library);
            label.left = cover.right + pad;
        }
        if (!item.right.empty()) {
            auto value = label;
            value.left = label.left + GhUiW(label)*.52f;
            label.right = value.left - gap;
            Text(item.right.c_str(),Type::Detail,value,
                 Color(selected ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT_DIM),DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        Text(item.title.c_str(),Type::Tile,label,Color(selected ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT));
    }

    if (visible < vm.count) {
        const float pitch = GhUiH(body)/vm.count;
        const auto thumb = D2D1::RectF(split-4.f*unit,body.top+start*pitch,
                                       split-unit,body.top+(start+visible)*pitch);
        Fill(thumb,Color(GH_ROLE_ACCENT));
    }

    // Size the card to its content. At large type reserve the caption's lines
    // first, then crop the image to the remaining space without stretching.
    const float left = split + gap, width = body.right-left;
    const float titleH = 54.f*fs, summaryH = 72.f*fs;
    const float captionH = titleH + summaryH + 2.f*pad;
    const float artH = (std::max)(0.f,(std::min)(width*9.f/16.f,GhUiH(body)-captionH));
    const auto art = D2D1::RectF(left,body.top,body.right,body.top+artH);
    auto caption = D2D1::RectF(left,art.bottom,body.right,(std::min)(body.bottom,art.bottom+captionH));
    if (artH > 1.f && !GhUiArtDraw(art,game->art,GH_ART_HERO,1.f,.40f) &&
            !GhUiArtDraw(art,game->art,GH_ART_COVER,1.f,.30f)) {
        Panel(art,Color(GH_ROLE_PANEL_ALT),unit);
        const float side = (std::min)(artH*.48f,110.f*unit);
        const auto icon = GhUiCenterBox(art,side,side);
        GhMetroTileGlyph(icon,GhMetroGlyph::Library);
    }
    Panel(caption,Color(GH_ROLE_PANEL),unit);
    auto copy = GhUiInset(caption,pad,pad);
    auto title = GhUiCutTop(copy,(std::min)(titleH,GhUiH(copy)));
    Text(game->name,Type::Feature,title,Color(GH_ROLE_TEXT));
    Summary(game->description,copy,Color(GH_ROLE_TEXT_DIM));
}
