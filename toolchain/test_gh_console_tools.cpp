#include "../src/loader/gh_console_notice.h"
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
}
