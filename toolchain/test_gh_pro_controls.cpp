#include "gh_pro_controls.h"
#include "gh_cursor_ring.h"
#include <cassert>
#include <cstdio>

using namespace ghcontrols;

static void TestChords()
{
    Modifiers mods{};
    for (int i=0;i<ButtonCount;++i) {
        for (int j=0;j<ButtonCount;++j)
            assert(ValidPair(i,j)==(i!=j && !(i==12 && j==13) && !(i==13 && j==12)));
    }
    constexpr auto lb=Bit(4), rb=Bit(5), a=Bit(0), b=Bit(1);
    Chords state;
    mods[0]=5;
    mods[1]=5;
    state.Poll(0,mods);
    auto event=state.Poll(lb,mods);
    assert(!event.single && !event.combo);
    event=state.Poll(lb|a|b,mods);
    assert(!event.single && event.newCombo==(a|b));
    assert(!state.Poll(lb|a|b,mods).newCombo);
    event=state.Poll(a,mods);
    assert(!event.single && event.combo==a);
    assert(!state.Poll(0,mods).single);
    // Tap the layer button. It gets exactly one single action.
    state.Poll(lb,mods);
    assert(state.Poll(0,mods).newSingle==lb);
    assert(!state.Poll(0,mods).newSingle);
    // A button held before its modifier retains its original mapping.
    assert(state.Poll(a,mods).newSingle==a);
    event=state.Poll(a|lb,mods);
    assert(event.single==a && !event.combo);
    state.Poll(0,mods);
    state.Reset();
    assert(!state.Poll(a|lb,mods).combo);
    assert(!state.Poll(a,mods).single);
    state.Poll(0,mods);
    // Repeat polls, held buttons at entry and the guide chord never leak scroll ticks.
    int delta=0;
    for (auto sample : {rb,rb,rb,uint16_t{},rb,uint16_t{}}) {
        if (state.Poll(sample,mods).newSingle & rb) delta+=WheelStep;
    }
    assert(delta==240);
    constexpr uint16_t guide=Bit(12)|Bit(13);
    assert(!state.Poll(guide,mods).single);
    assert(!state.Poll(Bit(12),mods).single);
    assert(!state.Poll(0,mods).single);
    constexpr auto up=Bit(8);
    assert(state.Poll(up|a,mods).newSingle==(up|a));
    state.Transfer(up,up|a);
    event=state.Poll(up|a,mods);
    assert(event.single==up && !event.newSingle);
    state.Poll(0,mods);
    assert(state.Poll(up|a,mods).newSingle==(up|a));
    state.Reset();
    state.Transfer(up,up);
    assert(!state.Poll(up,mods).single); // held at reconnect
    state.Poll(0,mods);
    mods[8]=5;
    state.Poll(lb,mods);
    assert(state.Poll(up|lb,mods).newCombo==up);
    state.Transfer(up,up|lb);
    event=state.Poll(up,mods);
    assert(event.combo==up && !event.newCombo && !event.single);
    assert(!state.Poll(0,mods).single);
    assert(WheelDelta(-1)==-120 && WheelDelta(0)==0 && WheelDelta(1)==120);
    assert(WheelDelta(32767)==32767 && WheelDelta(-32768)==-32768);
}

static void TestMenuTransitions()
{
    MenuFocus menu;
    const auto a=Bit(0), up=Bit(8), r3=Bit(7);
    menu.Update(true,false,0,0);
    assert(!menu.active); // the initial synthetic cursor is not proof of a menu
    menu.Update(true,false,a|up,up);
    assert(menu.active && menu.blockedButtons==a);
    menu.Update(true,false,0,0);
    assert(menu.active && !menu.blockedButtons);
    menu.Update(true,false,a,a);
    assert(menu.active && !menu.blockedButtons);
    menu.Update(false,false,a,0);
    assert(!menu.active && menu.blockedButtons==a);
    menu.Update(false,false,0,0);
    menu.Update(true,true,0,0);
    assert(menu.active); // the game showed its menu
    menu.Update(true,true,r3,r3);
    assert(!menu.active && menu.blockedButtons==r3);
    menu.Update(true,true,r3,0);
    assert(!menu.active);
    menu.Update(true,true,up,up);
    assert(menu.active);
    menu.Update(false,false,0,0);
    menu.Update(true,true,0,0,true);
    assert(!menu.active && menu.visible);
    menu.Update(true,true,r3,r3,true);
    assert(menu.active);
    menu.Update(true,true,0,0,true);
    assert(menu.active); // held action never forces the pointer back on
    assert(MenuStickDirection(-15000,200)==0);
    assert(MenuStickDirection(-18000,17000)==Bit(10));
    assert(MenuStickDirection(17000,18000)==up);
}

static void TestProfileScopes()
{
    assert(LocalKey(L"USB:/games/One/launch.EXE")==LocalKey(L"usb:\\games\\one\\launch.exe"));
    assert(LocalKey(L"games/one.exe")!=LocalKey(L"games/two.exe"));
    assert(LocalKey(L"apps/one/launch.exe")!=LocalKey(L"apps/two/launch.exe"));
    assert(ScopeName(70,true,1)!=ScopeName(70,true,2));
    assert(ScopeName(70,false,1)!=ScopeName(70,true,1));
    assert(ScopeName(70,true,1)!=ScopeName(71,true,1));
    assert(ScopeName(70,true,0)!=ScopeName(70,true,1));
    char id[32]{};
    int enabled=0;
    assert(ReadChoice("+builtin-source",id,enabled) && enabled && std::string(id)=="builtin-source");
    assert(ReadChoice("-my_saved-layout",id,enabled) && !enabled && std::string(id)=="my_saved-layout");
    assert(ReadChoice(std::string("+")+std::string(31,'a'),id,enabled));
    assert(!ReadChoice(std::string("+")+std::string(32,'a'),id,enabled));
    for (auto bad : {"","-","+../profile","one","+a/b","+x.txt","++ok","-a\nb"})
        assert(!ReadChoice(bad,id,enabled));
    assert(!ReadChoice(std::string_view("+a\0b",4),id,enabled));
    for (int vk=1;vk<=255;++vk) {
        const auto encoded=KeyTarget(vk);
        assert(encoded.substr(0,4)=="key ");
        assert(ReadKey(encoded.c_str()+4)==vk);
    }
    assert(ReadKey("9")=='9' && ReadKey("a")=='A' && ReadKey("13")==13);
    assert(ReadKey("0x08")==8 && ReadKey("0x09")==9 && ReadKey("0x")==0);
}

static void TestPointer()
{
    // Menu wrapping lands directly at the opposite edge, retaining overshoot.
    assert(PointerX(1, -2, 640, true)==639);
    assert(PointerX(637, 5, 640, true)==2);
    assert(PointerX(640, -1, 640, true)==638);
    assert(PointerX(1, -2, 640, false)==0 && PointerX(639, 5, 640, false)==640);
    assert(PointerX(3, -2000, 5, true)==3 && PointerX(0, 10, 0, true)==0);
    StickPointer pointer;
    assert(pointer.Poll(3000,3000,4500,100,16).x==0);
    int near=0;
    for (int i=0;i<100;++i) near+=pointer.Poll(5000,0,4500,100,10).x;
    assert(near>=5 && near<=7);
    auto distance=[](unsigned period, int sensitivity=100) {
        StickPointer p;
        int sum=0;
        for (unsigned t=0;t<1000;t+=period) sum+=p.Poll(32767,0,4500,sensitivity,period).x;
        return sum;
    };
    assert(distance(5)==distance(10));
    assert(distance(10)==distance(20) && distance(20)==1400);
    assert(distance(10,150)==2100 && distance(10,50)==700);
    for (unsigned width : {480u,640u,960u,1920u}) {
        StickPointer fast, fine;
        int travel=0, nudge=0;
        for (int i=0;i<100;++i) {
            travel+=fast.Poll(32767,0,6500,100,10,width).x;
            nudge+=fine.Poll(0,-8500,6500,100,10,width).y;
        }
        assert(std::abs(travel-1400.*width/1920.)<1.1);
        assert(nudge<0 && -nudge<travel/20);
    }
    pointer.Reset();
    auto slow=pointer.Poll(-32768,-32768,4500,200,10000);
    assert(slow.x==slow.y && slow.x<0 && slow.x>=-90);
    auto neutral=pointer.Poll(0,0,0,100,16);
    assert(neutral.x==0 && neutral.y==0);
}

static void TestCursorShape()
{
    using namespace ghcursor;
    for (const auto origin : {std::array<int,2>{-8,-8},{6,7},{22,22},{-2,16}}) {
        constexpr int w=31,h=31;
        std::array<int,w*h> painted{};
        for (int i=0;i<Mask.count;++i) {
            auto run=Mask.rects[i];
            if (!Clip(run,origin[0],origin[1],w,h)) continue;
            for (int y=run.t;y<run.b;++y) for (int x=run.l;x<run.r;++x) {
                const int dx=x+origin[0],dy=y+origin[1];
                assert(dx>=0 && dy>=0 && dx<w && dy<h);
                assert(++painted[dy*w+dx]==1);
            }
        }
        for (int y=0;y<h;++y) for (int x=0;x<w;++x)
            assert(painted[y*w+x]==int(Covered(x-origin[0],y-origin[1])));
    }
    assert(!Covered(Radius,Radius));
    assert(Pixel(8,0)!=Pixel(8,2)); // dark edge and light centre line
}

int main()
{
    TestChords();
    TestProfileScopes();
    TestMenuTransitions();
    TestPointer();
    TestCursorShape();
    puts("Controller chord, wheel, precision pointer and clipped cursor tests passed.");
}
