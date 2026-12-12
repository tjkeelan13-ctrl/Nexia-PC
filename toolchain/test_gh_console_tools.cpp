#include "../src/loader/gh_console_notice.h"
#include "../src/loader/gh_console_home.h"
#include "../src/loader/gh_metro_menu.h"
#include "../src/loader/gh_game_return.h"
#include <cassert>
#include <string>
int main() {
    using namespace ghconsole;
    GhMetroMenu menu;
    menu.SetShelf(true);
    menu.SetRecent(true);
    assert(menu.Shelf() && !menu.OnBottomRow());
    menu.Apply(ghinput::Down);
    assert(menu.OnBottomRow());
    menu.Apply(ghinput::NextTab);
    assert(!menu.Shelf() && menu.Hub()==GhMetroHub::System);
    menu.Apply(ghinput::Down);
    assert(menu.Apply(ghinput::Open)==GhDashboardAction::Tools);
    menu.Apply(ghinput::PreviousTab);
    assert(menu.Shelf() && menu.OnBottomRow());
    for (const float scale : {.8f,1.f,1.4f}) {
        auto frame=GhMetroArrange({30,15,1250,705},scale,GhMetroHub::Home);
        frame.ReserveShelf();
        assert(frame.board.b<frame.shelf.t && frame.shelf.b<frame.footer.t);
        for(int i=0;i<5;++i) {
            auto r=frame.Card(i);
            assert(r.l>=frame.board.l-1 && r.r<=frame.board.r+1 && r.b>r.t);
            assert(GhMetroTarget(menu,frame,r.l+1,r.t+1).kind==GhMetroHit::None);
            if(i) assert(frame.Card(i-1).r<r.l);
        }
    }
    Notices events;
    assert(events.Current(1000) == Event::None);
    events.Post(Event::Connected, 1000);
    events.Post(Event::Connected, 1001);
    events.Post(Event::Downloaded, 1002);
    events.Post(Event::Repaired, 1200);
    assert(events.Current(4199) == Event::Connected);
    assert(events.Current(4200) == Event::Downloaded);
    assert(events.Current(7400) == Event::Repaired);
    assert(events.Current(20000) == Event::None);
    for (int i=0;i<20;++i) events.Post(Event::Downloaded,20001);
    assert(events.Current(36001) == Event::None);
    Pacer p;
    constexpr uint64_t m = 1024*1024;
    assert(!p.Delay(10*m,false));
    assert(p.Delay(11*m,true) == 32);
    assert(!p.Delay(11*m,true));
    assert(!p.Delay(11*m+m/8,true));
    assert(p.Delay(11*m+m/4,true) == 8);
    assert(p.Delay(100*m,true) == 48);
    assert(!p.Delay(102*m,false));
    assert(!p.Delay(0,true));
    ghhome::Shelf home, copy;
    assert(home.Toggle("g10") && home.Toggle("t2"));
    home.Played("g10",9);
    home.Played("g11",7);
    home.Played("g10",12);
    assert(copy.Load(home.Save()) && copy.Save()==home.Save());
    assert(copy.Last("g10",8)==12 && copy.Last("g10",13)==13 && copy.Last("g99",0)==0);
    assert(!copy.Load("NXS1\\np ../../bad\\n"));
    assert(!copy.Load("NXS1\\np g10\\np g10\\n"));
    assert(!copy.Load("NXS1\\n0 g10\\n"));
    assert(copy.Pinned("g10") && copy.Toggle("g10") && !copy.Pinned("g10"));
    for (int i=0; i<50; ++i) {
        const auto key = "a"+std::to_string(i);
        home.Toggle(key); home.Played(key,100+i);
    }
    assert(home.pins.size()==ghhome::MaxPins && home.history.size()==ghhome::MaxRecent);
    assert(copy.Load(home.Save()) && copy.Save()==home.Save());
    const auto rows = ghhome::Recent({{"g1",1,11},{"g1",0,11},{"g4",4,6},{"g2",2,0},
                                      {"g3",3,8},{"g5",5,9},{"g6",6,7},{"g7",7,10}});
    assert((rows==std::vector<int>{1,7,5,3,6}));
    for (const auto tile : {GhDashboardAction::QuickPlay,GhDashboardAction::Favorite}) {
        ghlibrary::GameReturn returned{{{7,L"launch.exe",3},0,L"",true},tile};
        const auto bytes = returned.Save([](const auto& value){return std::string(value.begin(),value.end());});
        const auto restored = ghlibrary::GameReturn::Load(bytes,[](const auto& value){return std::wstring(value.begin(),value.end());});
        assert(restored && restored->tile==tile && restored->page.home);
        const std::vector<ghhome::Entry> reordered{{"g1",0,99},{"g7",1,77}};
        assert(ghhome::Find(reordered,"g"+std::to_string(restored->page.game.app))==1);
        assert(ghhome::Find(reordered,"g9")==-1);
    }
    ghhome::Fade fade;
    assert(fade.Step(1,1000)==0 && fade.Step(1,1290)==1);
    assert(fade.Step(2,1300)==0 && fade.previous==1);
    assert(fade.Step(3,1340)==0 && fade.previous==1);
    assert(fade.Step(3,1480)==.5f);
    assert(fade.Step(3,1630)==1 && !fade.previous);
}
