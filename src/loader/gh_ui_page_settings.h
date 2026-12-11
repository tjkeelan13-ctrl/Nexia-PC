// Shared native and off-console Settings page. Rows are read from the selected
// tab only. A dropdown displays a small window around the controller selection.
#pragma once
#include "gh_settings_menu.h"
#include "gh_ui_page_dashboard.h"
#include "gh_ui_layout.h"
#include <string>
#include <vector>

struct GhSettingsPage {
    const ghsettings::Menu& menu;
    const std::vector<std::wstring>& choices;
    const wchar_t* theme;
    const wchar_t* textSize;
    const wchar_t* status;
};

inline const wchar_t* GhSettingsValue(const GhSettingsPage& vm, ghsettings::Action action)
{
    using enum ghsettings::Action;
    switch (action) {
    case Theme: return vm.theme;
    case TextSize: return vm.textSize;
    case Appearance: return L"Themes and screen margins";
    case Sounds: return g_ghThemeSettings.dashboardSounds ? L"On" : L"Off";
    case Bindings: return L"Game and player profiles";
    case Reports: return L"Inbox receipts and sharing";
    case Memory: return L"Local storage and memory test";
    default: return L"";
    }
}

inline void GhSettingsListRow(void* data, int index, GhUiRow& row)
{
    row.reset();
    auto& vm = *static_cast<const GhSettingsPage*>(data);
    if (vm.menu.dropdown) {
        if (index >= 0 && index < int(vm.choices.size())) row.title.setElided(vm.choices[index].c_str());
        return;
    }
    const auto action = vm.menu.At(index);
    row.title.set(ghsettings::Name(action));
    row.right.setElided(GhSettingsValue(vm,action));
}

inline void GhUiPageSettings(const GhSettingsPage& vm)
{
    using namespace ghsettings;
    const auto& menu = vm.menu;
    const auto action = menu.At(menu.row);
    if (!GhDashboardSteelTheme()) {
        GhUiListVM list;
        list.chrome.title.set(L"Settings");
        for (int i=0; i<menu.Tabs(); ++i) list.chrome.addTab(TabNames[i],L"");
        list.chrome.tab = int(menu.tab);
        list.chrome.subline.set(menu.dropdown ? Name(action) : TabNames[int(menu.tab)]);
        list.chrome.status.setElided(vm.status);
        list.chrome.addHint(GH_GLYPH_A,L"Select");
        list.chrome.addHint(GH_GLYPH_B,L"Back");
        list.chrome.addHint(GH_GLYPH_LB,L"Previous tab");
        list.chrome.addHint(GH_GLYPH_RB,L"Next tab");
        list.count = menu.dropdown ? int(vm.choices.size()) : menu.Count();
        list.sel = menu.dropdown ? menu.choice : menu.row;
        list.ctx = const_cast<GhSettingsPage*>(&vm);
        list.fill = GhSettingsListRow;
        GhUiPageList(list);
        GhUiRevealMenu(ghuimotion::MenuPage::Settings, unsigned(menu.tab));
        return;
    }
    using ghmetro::Rect;
    using ghmetro::Type;
    const auto frame = ghmetro::Frame();
    const float s = frame.unit, fs = s*g_ghUi.textScale;
    ghmetro::PrepareType(fs);
    GhUiBeginMotionFrame(L"Settings");
    GhMetroBackdrop(GhUiScreen());
    ghmetro::Text(L"settings",Type::Tab,Rect(frame.header),ghmetro::Color(GH_ROLE_TEXT_ON_BG));
    ghmetro::Text(L"nexia pc",Type::Brand,Rect(frame.brand),ghmetro::Color(GH_ROLE_TEXT_ON_BG),DWRITE_TEXT_ALIGNMENT_TRAILING);
    const auto board = Rect(frame.board);
    const float tabHeight = 58.f*fs;
    const float tabWidth = (GhUiW(board) - (menu.Tabs()-1)*frame.gap)/menu.Tabs();
    for (int i=0; i<menu.Tabs(); ++i) {
        const float x = board.left + i*(tabWidth+frame.gap);
        const auto r = D2D1::RectF(x,board.top,x+tabWidth,board.top+tabHeight);
        const bool active = i == int(menu.tab);
        GhUiFocusPaint hover(ghuimotion::Part::Tab,i,r,false);
        ghmetro::Panel(r,ghmetro::Color(active ? GH_ROLE_SELECTION : GH_ROLE_PANEL_ALT),s);
        ghmetro::Text(TabNames[i],Type::Tile,GhUiInset(r,14.f*s,1.f*s),ghmetro::white);
        if (active) ghmetro::Fill(D2D1::RectF(r.left,r.bottom-4.f*s,r.right,r.bottom),ghmetro::Color(GH_ROLE_ACCENT));
    }

    const float top = board.top + tabHeight + frame.gap;
    const float split = board.left + GhUiW(board)*.36f;
    const auto side = D2D1::RectF(board.left,top,split-frame.gap,board.bottom);
    GhMetroFeatureArt(side,false);
    ghmetro::Fill(side,ghmetro::Color(GH_ROLE_PANEL),.91f);
    const auto glyph = menu.tab == Tab::Display ? GhMetroGlyph::Themes :
                       menu.tab == Tab::Controls ? GhMetroGlyph::Library : GhMetroGlyph::Diagnostics;
    const float iconSize = (std::min)(GhUiH(side)*.32f,100.f*s);
    GhMetroTileGlyph(D2D1::RectF(side.left+22.f*s,side.top+18.f*s,
                    side.left+22.f*s+iconSize,side.top+18.f*s+iconSize),glyph);
    const auto inner = GhUiInset(side,22.f*s,10.f*s);
    const float slot = 42.f*fs;
    ghmetro::Text(TabNames[int(menu.tab)],Type::Feature,D2D1::RectF(inner.left,inner.bottom-slot*2.5f,
            inner.right,inner.bottom-slot),ghmetro::white);
    const auto note = *vm.status ? vm.status :
        menu.dropdown ? L"Choose an option" : menu.tab == Tab::Diagnostics ? L"Testing and reports" :
        menu.tab == Tab::Controls ? L"Player preferences" : L"Dashboard preferences";
    ghmetro::Text(note,Type::Detail,D2D1::RectF(inner.left,inner.bottom-slot,inner.right,inner.bottom),ghmetro::Color(GH_ROLE_TEXT_DIM));

    const auto area = D2D1::RectF(split,top,board.right,board.bottom);
    const int count = menu.dropdown ? int(vm.choices.size()) : menu.Count();
    const int selected = menu.dropdown ? menu.choice : menu.row;
    const int visible = (std::min)(menu.dropdown ? 4 : 3,count);
    if (!visible) return;
    const int start = std::clamp(selected-visible/2,0,count-visible);
    const float height = (GhUiH(area) - (visible-1)*frame.gap)/visible;
    for (int n=0; n<visible; ++n) {
        const int index = start+n;
        const float y = top+n*(height+frame.gap);
        const auto row = D2D1::RectF(area.left,y,area.right,y+height);
        const bool focused = index == selected;
        GhUiFocusPaint motion(ghuimotion::Part::Choice,2000+int(menu.tab)*32+index,row,focused);
        ghmetro::Panel(row,ghmetro::Color(focused ? GH_ROLE_SELECTION : GH_ROLE_PANEL_ALT),s);
        if (focused) ghmetro::Focus(row,s);
        const auto in = GhUiInset(row,19.f*s,3.f*s);
        if (menu.dropdown) {
            ghmetro::Text(vm.choices[index].c_str(),Type::Tile,in,ghmetro::white);
        } else {
            const auto a = menu.At(index);
            const auto mid = (in.top+in.bottom)*.5f;
            const auto labelHeight = (std::min)(GhUiH(in)*.54f,46.f*fs);
            const auto valueHeight = (std::min)(GhUiH(in)-labelHeight,35.f*fs);
            const auto labelTop = mid-(labelHeight+valueHeight)*.5f;
            ghmetro::Text(Name(a),Type::Tile,D2D1::RectF(in.left,labelTop,in.right-42.f*s,labelTop+labelHeight),ghmetro::white);
            ghmetro::Text(GhSettingsValue(vm,a),Type::Detail,D2D1::RectF(in.left,labelTop+labelHeight,
                in.right-42.f*s,labelTop+labelHeight+valueHeight),ghmetro::Color(GH_ROLE_TEXT_DIM_ON_BG));
            const bool choices = a == Action::Theme || a == Action::TextSize;
            ghmetro::Text(choices ? L"▾" : L"›",Type::Tile,D2D1::RectF(in.right-38.f*s,in.top,in.right,in.bottom),ghmetro::white,DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    const auto footer = Rect(frame.footer);
    float x = footer.left;
    ghmetro::Hint(x,footer,fs,L"A",L"Select",0x197342,85.f);
    ghmetro::Hint(x,footer,fs,L"B",L"Back",0x8E3F3E,85.f);
    ghmetro::Hint(x,footer,fs,L"LB",L"Previous tab",0x395B70,146.f);
    ghmetro::Hint(x,footer,fs,L"RB",L"Next tab",0x395B70,118.f);
    GhUiRevealMenu(ghuimotion::MenuPage::Settings, unsigned(menu.tab), D2D1::RectF(board.left,top,board.right,board.bottom));
}
