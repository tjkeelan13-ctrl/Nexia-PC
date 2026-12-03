#include "../src/loader/gh_library_focus.h"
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
