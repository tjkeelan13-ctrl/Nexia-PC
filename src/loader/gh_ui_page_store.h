// Native Store pages. All art is supplied by the public catalog image provider.
#pragma once
#include "gh_ui_page_dashboard.h"
#include "gh_store_browse_nav.h"

struct GhStoreCard {
    uint32_t app = 0;
    std::wstring name, price;
    int discount = 0;
    std::wstring compatibility;
    int libraryRow = -1;
    std::string image,quote;
};
struct GhStoreBrowseVM {
    int category = 1, selected = 0;
    bool rail = true;
    std::wstring query, status;
    std::vector<GhStoreCard> cards;
};
struct GhStoreProductVM {
    GhStoreCard card;
    std::wstring description, meta, status;
    int selected = 0;
    bool confirmed = false;
    int scroll = 0;
    bool wishlisted = false;
    std::wstring compatibility;
};

namespace ghstoreui {
inline constexpr const wchar_t* Categories[] = {L"Search",L"New releases",L"Top sellers",L"Deals",L"Wishlist",L"For you"};
inline void Art(const D2D1_RECT_F& r, uint32_t app, float unit) {
    if (GhUiArtDraw(r,app,GH_ART_STORE,1.f,.45f)) return;
    using namespace ghmetro;
    Panel(r,Mix(Color(GH_ROLE_PANEL_ALT),Color(GH_ROLE_SELECTION),27),unit);
    const float size=(std::min)(GhUiH(r)*.55f,110.f*unit);
    GhMetroTileGlyph(GhUiCenterBox(r,size,size),GhMetroGlyph::Library);
}
inline void Card(const GhStoreCard& card, D2D1_RECT_F r, bool focus, bool large, float unit, float fs) {
    using namespace ghmetro;
    GhUiFocusPaint animation(ghuimotion::Part::Cover,card.app,r,focus);
    const auto titleH=(large ? 58.f : 40.f)*fs;
    const auto metaH=card.price.empty() ? 0.f : 33.f*fs;
    const float pad=(large ? 20.f : 13.f)*unit;
    if (card.libraryRow<0 || !GhUiArtDraw(r,card.app,GH_ART_HERO,1.f,.45f)) Art(r,card.app,unit);
    const auto strip=D2D1::RectF(r.left,(std::max)(r.top,r.bottom-titleH-metaH-7.f*unit),r.right,r.bottom);
    Fill(strip,0x0a1724,.93f);
    if (card.discount>0) {
        const float tagH=37.f*fs;
        const auto tag=D2D1::RectF(r.left+pad,r.top+pad,(std::min)(r.right-pad,r.left+pad+90.f*fs),r.top+pad+tagH);
        Fill(tag,Color(GH_ROLE_SELECTION));
        const auto amount=L"−"+std::to_wstring(card.discount)+L"%";
        Text(amount.c_str(),Type::Detail,GhUiInset(tag,4.f*unit,0),Color(GH_ROLE_TEXT_ON_SEL),DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (!card.compatibility.empty()) {
        auto tag=D2D1::RectF(r.left+(GhUiW(r)*.42f),r.top+pad,r.right-pad,r.top+pad+35.f*fs);
        const float width=(std::min)(GhUiW(tag),GhUiMeasure(card.compatibility.c_str(),GH_TYPE_SMALL)+20.f*unit);
        tag.left=tag.right-width;
        Fill(tag,0x112534,.93f);
        GhUiTextDraw(card.compatibility.c_str(),GH_TYPE_SMALL,GhUiInset(tag,7.f*unit,0),
                     GH_ROLE_TEXT,DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    auto words=GhUiInset(strip,pad,2.f*unit);
    Text(card.name.c_str(),large ? Type::Feature : Type::Tile,GhUiCutTop(words,(std::min)(GhUiH(words),titleH)),white);
    if (metaH>0) Text(card.price.c_str(),Type::Detail,words,0xc2dce9);
    if (focus) Focus(r,unit);
}

inline D2D1_RECT_F Slot(D2D1_RECT_F grid,int slot,float gap) {
    const float split=grid.left+GhUiW(grid)*.56f;
    const float band=grid.top+GhUiH(grid)*.64f;
    const float mid=(grid.top+band)*.5f;
    switch (slot) {
    case 0: return D2D1::RectF(grid.left,grid.top,split-gap,band-gap);
    case 1: return D2D1::RectF(split,grid.top,grid.right,mid-gap);
    case 2: return D2D1::RectF(split,mid,grid.right,band-gap);
    case 3: return D2D1::RectF(grid.left,band,split-gap,grid.bottom);
    default:return D2D1::RectF(split,band,grid.right,grid.bottom);
    }
}
}

inline void GhUiPageStore(const GhStoreBrowseVM& vm) {
    using namespace ghmetro;
    const float s=Frame().unit, fs=s*g_ghUi.textScale;
    if (!(s>0)) return;
    GhUiBackground(L"Steam Store");
    PrepareType(fs);
    auto safe=GhUiSafe();
    const float gap=12.f*s, pad=21.f*s;
    const float divide=safe.left+GhUiW(safe)*.24f;
    auto footer=GhUiCutBottom(safe,66.f*fs);
    const auto rail=D2D1::RectF(safe.left,safe.top,divide-gap,safe.bottom);
    auto pane=D2D1::RectF(divide+gap,safe.top,safe.right,safe.bottom);
    Fill(rail,Mix(Color(GH_ROLE_PANEL),Color(GH_ROLE_BG),12));
    auto inner=GhUiInset(rail,pad,pad);
    Text(L"Steam Store",Type::Feature,GhUiCutTop(inner,78.f*fs),Color(GH_ROLE_TEXT));
    Fill(GhUiCutTop(inner,2.f*s),Mix(Color(GH_ROLE_PANEL),Color(GH_ROLE_TEXT),20));
    inner.top+=18.f*s;
    const float h=(std::min)(82.f*fs,(GhUiH(inner)-(ghstorebrowse::Categories-1)*gap)/ghstorebrowse::Categories);
    for (int i=0;i<ghstorebrowse::Categories;++i) {
        auto r=GhUiCutTop(inner,h);
        inner.top+=gap;
        const bool active=vm.category==i, focus=vm.rail && active;
        GhUiFocusPaint animate(ghuimotion::Part::Tab,i,r,focus);
        Fill(r,Color(active ? GH_ROLE_SELECTION : GH_ROLE_PANEL_ALT));
        if (active) Fill(GhUiCutLeft(r,5.f*s),Color(GH_ROLE_ACCENT));
        auto text=GhUiInset(r,14.f*s,2.f*s);
        if (i==0) {
            const float size=(std::min)(31.f*s,GhUiH(text));
            GhMetroTileGlyph(GhUiCenterBox(GhUiCutLeft(text,size),size,size),GhMetroGlyph::Search);
            text.left+=8.f*s;
        }
        Text(ghstoreui::Categories[i],Type::Tile,text,Color(active ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT));
        if (focus) Focus(r,s);
    }
    auto title=GhUiCutTop(pane,78.f*fs);
    std::wstring heading=ghstoreui::Categories[std::clamp(vm.category,0,ghstorebrowse::Categories-1)];
    if (vm.category==0 && !vm.query.empty()) heading=L"Results for “"+vm.query+L"”";
    const int count=int(vm.cards.size()), base=vm.selected/ghstorebrowse::Tiles*ghstorebrowse::Tiles;
    if (count>ghstorebrowse::Tiles) {
        auto countBox=GhUiCutRight(title,(std::min)(148.f*fs,GhUiW(title)*.24f));
        const auto range=std::to_wstring(base+1)+L"–"+std::to_wstring((std::min)(count,base+ghstorebrowse::Tiles))+L" / "+std::to_wstring(count);
        Text(range.c_str(),Type::Detail,countBox,Color(GH_ROLE_TEXT_DIM_ON_BG),DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    Text(heading.c_str(),Type::CurrentTab,title,Color(GH_ROLE_TEXT_ON_BG));
    pane.top+=gap;
    if (count) {
        if (!vm.status.empty()) Text(vm.status.c_str(),Type::Detail,GhUiCutBottom(pane,42.f*fs),Color(GH_ROLE_TEXT_DIM_ON_BG));
        for (int i=base;i<(std::min)(count,base+ghstorebrowse::Tiles);++i)
            ghstoreui::Card(vm.cards[i],ghstoreui::Slot(pane,i-base,gap),!vm.rail && i==vm.selected,i==base,s,fs);
    } else {
        Fill(pane,Color(GH_ROLE_PANEL),.75f);
        Text(vm.status.c_str(),Type::Tile,GhUiInset(pane,26.f*s,16.f*s),Color(GH_ROLE_TEXT),DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    GhUiChrome hints;
    hints.addHint(GH_GLYPH_A,vm.rail ? (vm.category==0 ? L"Search" : L"Browse") : L"Game details");
    hints.addHint(GH_GLYPH_Y,L"Refresh");
    hints.addHint(GH_GLYPH_LB,L"Previous");
    hints.addHint(GH_GLYPH_RB,L"Next");
    hints.addHint(GH_GLYPH_B,L"Back");
    GhUiHintBar(hints.hints,hints.hintCount,footer);
}

inline int GhUiPageStoreProduct(const GhStoreProductVM& vm) {
    using namespace ghmetro;
    auto s=Frame().unit, fs=s*g_ghUi.textScale;
    if (!(s>0)) return 0;
    GhUiBackground(L"Steam game details");
    PrepareType(fs);
    auto area=GhUiSafe();
    const float gap=18.f*s, pad=22.f*s;
    Text(L"Steam Store   /   Game details",Type::Detail,GhUiCutTop(area,45.f*fs),Color(GH_ROLE_TEXT_DIM_ON_BG));
    Text(vm.card.name.c_str(),Type::CurrentTab,GhUiCutTop(area,82.f*fs),Color(GH_ROLE_TEXT_ON_BG));
    auto footer=GhUiCutBottom(area,66.f*fs);
    const float split=area.left+GhUiW(area)*.62f;
    auto left=D2D1::RectF(area.left,area.top,split-gap,area.bottom);
    auto right=D2D1::RectF(split,area.top,area.right,area.bottom);
    auto image=GhUiCutTop(left,(std::min)(GhUiW(left)*.48f,GhUiH(left)*.57f));
    ghstoreui::Art(image,vm.card.app,s);
    Fill(left,Color(GH_ROLE_PANEL));
    auto text=GhUiInset(left,pad,pad);
    if (!vm.meta.empty()) Text(vm.meta.c_str(),Type::Detail,GhUiCutTop(text,43.f*fs),Color(GH_ROLE_TEXT_DIM));
    g_ghUi.dc->PushAxisAlignedClip(text,D2D1_ANTIALIAS_MODE_ALIASED);
    const float overflow=(std::max)(0.f,GhUiParagraphHeight(vm.description.c_str(),GH_TYPE_ITEM,GhUiW(text))-GhUiH(text));
    text.top-=(std::min)(overflow,float(vm.scroll)*64.f*fs);
    GhUiParagraph(vm.description.c_str(),GH_TYPE_ITEM,text,GH_ROLE_TEXT);
    g_ghUi.dc->PopAxisAlignedClip();

    Fill(right,Color(GH_ROLE_PANEL_ALT));
    right=GhUiInset(right,pad,pad);
    if (!vm.card.price.empty()) Text(vm.card.price.c_str(),Type::Feature,GhUiCutTop(right,65.f*fs),Color(GH_ROLE_TEXT));
    const wchar_t* actions[]={L"Open Steam on Xbox",L"Show Steam QR code",vm.confirmed ? L"Open in library" : L"Check ownership",
        vm.wishlisted ? L"Remove from wishlist" : L"Add to wishlist"};
    for (int i=0;i<4;++i) {
        auto button=GhUiCutTop(right,(std::min)(58.f*fs,GhUiH(area)*.123f));
        const bool focus=vm.selected==i;
        GhUiFocusPaint animate(ghuimotion::Part::Choice,i,button,focus);
        Panel(button,Color(focus ? GH_ROLE_SELECTION : GH_ROLE_PANEL),s);
        Text(actions[i],Type::Tile,GhUiInset(button,pad,2.f*s),Color(focus ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT));
        if (focus) Focus(button,s);
        right.top+=gap*.7f;
    }
    right.top+=gap*.4f;
    const auto compatibility=vm.compatibility.empty() ? L"Xbox compatibility unknown" : vm.compatibility.c_str();
    const float compatH=GhUiParagraphHeight(compatibility,GH_TYPE_SMALL,GhUiW(right));
    GhUiParagraph(compatibility,GH_TYPE_SMALL,GhUiCutTop(right,(std::min)(GhUiH(right),compatH+5.f*s)),GH_ROLE_TEXT);
    right.top+=gap*.4f;
    GhUiParagraph(vm.status.empty() ? L"Steam handles checkout and shows the final price for your account." : vm.status.c_str(),GH_TYPE_SMALL,right,GH_ROLE_TEXT_DIM);
    GhUiChrome hints;
    hints.addHint(GH_GLYPH_A,L"Select"); hints.addHint(GH_GLYPH_B,L"Back");
    if (overflow>1.f) { hints.addHint(GH_GLYPH_LB,L"Scroll up"); hints.addHint(GH_GLYPH_RB,L"Scroll down"); }
    GhUiHintBar(hints.hints,hints.hintCount,footer);
    return int(std::ceil(overflow/(64.f*fs)));
}

inline constexpr const wchar_t* GhStoreKeys[] = {L"1234567890",L"qwertyuiop",L"asdfghjkl",L"zxcvbnm-'."};
inline constexpr const wchar_t* GhStoreEditKeys[] = {L"Space",L"Delete",L"Search"};
inline int GhStoreKeyCount(int row) { return row==4 ? 3 : int(wcslen(GhStoreKeys[row])); }
inline void GhUiPageStoreSearch(const std::wstring& term, int row, int column, bool systemKeyboard) {
    using namespace ghmetro;
    GhUiBackground(L"Search Steam");
    const float s=Frame().unit, fs=s*g_ghUi.textScale;
    if (!(s>0)) return;
    PrepareType(fs);
    auto area=GhUiSafe();
    Text(L"Search Steam",Type::CurrentTab,GhUiCutTop(area,84.f*fs),Color(GH_ROLE_TEXT_ON_BG));
    auto footer=GhUiCutBottom(area,64.f*fs);
    const float gap=10.f*s;
    auto box=GhUiCutTop(area,(std::min)(84.f*fs,GhUiH(area)*.19f));
    Panel(box,Color(GH_ROLE_PANEL_ALT),s);
    Text(term.empty() ? L"Game title" : term.c_str(),Type::Feature,GhUiInset(box,20.f*s,2.f*s),
         Color(term.empty() ? GH_ROLE_TEXT_DIM : GH_ROLE_TEXT));
    area.top+=gap*2.f;
    if (!systemKeyboard) {
        const float height=(std::min)(84.f*fs,(GhUiH(area)-4.f*gap)/5.f);
        for (int y=0;y<5;++y) {
            const auto keys=GhUiCutTop(area,height);
            area.top+=gap;
            const int n=GhStoreKeyCount(y);
            const float w=(GhUiW(keys)-(n-1)*gap)/n;
            for (int x=0;x<n;++x) {
                const auto key=D2D1::RectF(keys.left+x*(w+gap),keys.top,keys.left+x*(w+gap)+w,keys.bottom);
                const bool focused=row==y && column==x;
                GhUiFocusPaint anim(ghuimotion::Part::Choice,10*y+x,key,focused);
                Panel(key,Color(focused ? GH_ROLE_SELECTION : GH_ROLE_PANEL),s);
                const wchar_t ch[2]={y<4 ? GhStoreKeys[y][x] : L' ',0};
                Text(y<4 ? ch : GhStoreEditKeys[x],Type::Tile,key,Color(focused ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT),DWRITE_TEXT_ALIGNMENT_CENTER);
                if (focused) Focus(key,s);
            }
        }
    }
    GhUiChrome hints;
    if (!systemKeyboard) { hints.addHint(GH_GLYPH_A,L"Select"); hints.addHint(GH_GLYPH_X,L"System keyboard"); }
    hints.addHint(GH_GLYPH_START,L"Search"); hints.addHint(GH_GLYPH_B,systemKeyboard ? L"Return" : L"Cancel");
    GhUiHintBar(hints.hints,hints.hintCount,footer);
}
