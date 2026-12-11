#include "gh_classic_controls.h"
#include "gh_pro_controls.h"
#include <cassert>
#include <cstdio>
using namespace ghclassic;

int main()
{
    assert(ReadConfig({})==DefaultKeys);
    const auto changed=ReadConfig(R"cfg(
        unbindall
        bind "w" "+moveleft"
        bind "s" "+back"
        bind "UPARROW" "+forward"  // game wrote a new forward key
        bind "d" "+moveright"
        bind "SPACE" "+forward"
        bind "k" "+jump"
        name "irrelevant"
        exec ../unrelated.cfg
    )cfg");
    assert(changed[Forward]==32 && changed[Left]=='W' && changed[Jump]=='K');
    auto cfg=ReadConfig("bind SPACE +moveleft\nbind W +jump\n");
    assert(cfg[Forward]==0 && cfg[Jump]=='W');
    cfg=ReadConfig("unbind SPACE\nbind F9 +jump\nbind F9 unrelated\n");
    assert(!cfg[Jump]); // an unbound jump must not press a direction, even if Space was rebound
    cfg=ReadConfig("bind SPACE +forward\nbind mwheeldown +jump\n");
    assert(cfg[Jump]==WheelDown);
    assert(ReadConfig("unbind space\nbind MOUSE2 +jump")[Jump]==2);
    assert(ReadConfig("bind SPACE \"+jump; +forward\"")[Jump]==0);
    assert(Key("JOY1")==0 && Key("kp_leftarrow")==100 && Key("F12")==123);
    assert(ReadConfig("\xef\xbb\xbfunbindall\r\nbind I +FORWARD\r\n")[Forward]=='I');
    assert(ReadConfig("// bind A +jump\r\nbind SPACE \"unterminated\r\n")==DefaultKeys);
    Movement stick;
    assert(stick.Poll(23000,0,8000)==0 && stick.Poll(11000,0,8000)==0);
    assert(stick.Poll(200,-300,8000)==0);
    assert(stick.Poll(4400,-7100,8000)==0);
    assert(stick.Poll(8800,9100,8000)==((1u<<Right)|(1u<<Forward)));
    assert(stick.Poll(6900,7100,8000)==((1u<<Right)|(1u<<Forward)));
    assert(stick.Poll(6000,5900,8000)==0);
    assert(stick.Poll(-32768,-32768,8000)==((1u<<Left)|(1u<<Back)));
    stick={};
    for (int tick=0;tick<20;++tick) assert(!stick.Poll(11000,0,8000)); // reconnect or new layout
    assert(!stick.Poll(0,0,8000));
    Movement noDeadzone;
    assert(!noDeadzone.Poll(15000,0,0));
    assert(!noDeadzone.Poll(-200,175,0));
    assert(noDeadzone.Poll(1,0,0)==(1u<<Right));
    ghcontrols::StickPointer look;
    int distance=0;
    for (int i=0;i<100;++i) {
        assert(stick.Poll(4500,0,8000)==0);
        distance+=look.Poll(4500,0,3000,100,10).x;
    }
    assert(distance>0);
    puts("Classic game configuration, split deadzones and neutral movement passed");
}
