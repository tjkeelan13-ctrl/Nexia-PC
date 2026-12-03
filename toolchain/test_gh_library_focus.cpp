#include "../src/loader/gh_game_return.h"
#include "../src/loader/gh_metro_menu.h"
#include <cassert>
#include <vector>

struct Row { uint32_t app; std::wstring guest; };
using Rows = std::vector<Row>;

int main()
{
    using ghlibrary::Focus;
    const Rows all{{10,L"A.exe"}, {20,L"first.exe"}, {20,L"game\\Run.exe"}, {21,L""}, {0,L"USB/game.exe"}};
    const auto installed = Focus::Capture(all,2);
    const Rows reordered{{21,L""},{20,L"first.exe"},{0,L"USB/game.exe"},{20,L"Game/RUN.exe"}};
    assert(installed.Find(reordered)==3);
    assert(installed.Find(Rows{}) == -1); // removed from the active filter
    assert(installed.Neighbour(Rows(2))==1);
    assert(installed.Neighbour(Rows{})==0);
    const auto progress = Focus::Capture(all,3);
    assert(progress.Find(Rows{{10,L""},{21,L"installed.exe"}})==1);
    assert(Focus::Capture(all,4).Find(Rows{{0,L"other.exe"},{0,L"usb\\Game.exe"}})==1);
    assert(Focus::Capture(all,4).Find(Rows{{0,L"other.exe"}})<0);
    assert(Focus::Capture(all,4).Find(Rows{{42,L"USB/game.exe"}})==0);
    assert(!ghlibrary::SameGuest(L"demo/game.exe",L"other/game.exe"));
    assert(Focus::Capture(all,-1).Find(all)==-1);
    // Large filtered walls restore by identity after unrelated inserts. The
    // production layout computes its visible window from the restored index.
    Rows many;
    for (uint32_t i=0; i<480; ++i) many.push_back({i+1,L""});
    const auto far = Focus::Capture(many,459);
    many.insert(many.begin(), {1001,L"new.exe"});
    assert(far.Find(many)==460);
    many.erase(many.begin()+460);
    assert(far.Find(many)==-1 && far.Neighbour(many)==459);

    // Modal tools may have changed the OSK buffer. Every return route applies
    // the original filter before searching rows for the original game.
    for (const int drawer : {0,1,2}) for (const bool home : {false,true}) {
        const std::wstring query = drawer ? L"ga" : L"";
        const auto origin = ghlibrary::PageOrigin::Open(all,2,drawer,query,home);
        int currentDrawer = 0;
        std::wstring currentQuery = L"workshop search";
        Rows visible;
        const int restored = origin.Return(visible,currentDrawer,currentQuery,[&] {
            assert(currentDrawer==drawer && currentQuery==query);
            visible = reordered;
        });
        assert(restored==3 && origin.home==home);
        assert(origin.Return(visible,currentDrawer,currentQuery,[&]{ visible.clear(); })==0);
    }

    // A clean host restart recreates its UI objects and reorders the library.
    // The navigation record restores the original row, drawer, search and tile.
    auto narrow = [](const std::wstring& s){ return std::string(s.begin(),s.end()); };
    auto wide = [](const std::string& s){ return std::wstring(s.begin(),s.end()); };
    using ghlibrary::GameReturn;
    for (const bool home : {false,true}) {
        auto tile = home ? GhDashboardAction::Recent : GhDashboardAction::Installed;
        GameReturn start{ghlibrary::PageOrigin::Open(all,2,1,L"pick\n\"quoted\"",home),tile};
        auto serialized = start.Save(narrow);
        auto returned = GameReturn::Load(serialized,wide);
        assert(returned && returned->page.home==home && returned->page.drawer==1);
        assert(returned->page.query==start.page.query);
        assert(returned->page.game.Find(reordered)==3 && returned->page.game.index==2);
        GhMetroMenu menu;
        menu.SetRecent(true);
        assert(menu.RestoreFocus(returned->tile) && menu.Focus()==tile);
        assert(menu.Apply(ghinput::Open)==tile);
        GhMetroMenu refreshing;
        if (home) {
            assert(!refreshing.RestoreFocus(tile) && refreshing.Focus()==GhDashboardAction::Library);
            refreshing.SetRecent(true);
            assert(refreshing.RestoreFocus(tile) && refreshing.Focus()==tile);
        }
        for (size_t cut=0;cut<serialized.size();++cut)
            assert(!GameReturn::Load(std::string_view(serialized).substr(0,cut),wide));
        assert(!GameReturn::Load(serialized+"extra",wide));
        serialized.replace(0,4,"NGR0");
        assert(!GameReturn::Load(serialized,wide));
    }
    assert(!GameReturn::Load("NGR1\n2\n",wide));
    assert(!GameReturn::Load("NGR1\n0\n1\n9\n3\n0\n1\n",wide));
    assert(!GameReturn::Load(std::string(GameReturn::MaxBytes+1,'x'),wide));

    // B / A / direction held across the title boundary cannot move the wall,
    // reopen a game or cancel another page. Fresh input on other axes works.
    using namespace ghinput;
    ghlibrary::ReleaseHeld gate;
    gate.Capture({uint16_t(A|B|DpadDown),0,-20000,true});
    auto masked=gate.Read({uint16_t(A|B|DpadDown|X),20000,-21000,true});
    assert(masked.buttons==X && masked.leftX==20000 && masked.leftY==0);
    masked=gate.Read({B,0,20000,true});
    assert(masked.buttons==0 && masked.leftY==20000);
    masked=gate.Read({A,0,-22000,true});
    assert(masked.buttons==A && masked.leftY==-22000);
    gate.Capture({B,18000,0,true});
    assert(!gate.Read({0,0,0,false}).connected);
    masked=gate.Read({B,18000,0,true});
    assert(masked.connected && masked.buttons==B && masked.leftX==18000);
}
