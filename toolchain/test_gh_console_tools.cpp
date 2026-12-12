#include "../src/loader/gh_console_notice.h"
#include "../src/loader/gh_console_home.h"
#include <cassert>
#include <string>
int main() {
    using namespace ghconsole;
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
    ghhome::Fade fade;
    assert(fade.Step(1,1000)==0 && fade.Step(1,1290)==1);
    assert(fade.Step(2,1300)==0 && fade.previous==1);
    assert(fade.Step(3,1340)==0 && fade.previous==1);
    assert(fade.Step(3,1480)==.5f);
    assert(fade.Step(3,1630)==1 && !fade.previous);
}
