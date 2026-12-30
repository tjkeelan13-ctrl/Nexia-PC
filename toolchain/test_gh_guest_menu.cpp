#include "gh_guest_menu.h"

#include <cassert>
#include <cstdio>

using namespace ghguestmenu;
using namespace ghinput;

int main()
{
    Router r;
    Sample pad;
    r.Poll(Mode::Gameplay,pad,0);
    pad.buttons=A; pad.lx=-22000; pad.rx=16000;
    r.Poll(Mode::Gameplay,pad,10);
    auto menu=r.Poll(Mode::Focus,pad,20);
    assert(!menu.actions && r.Capture()==MenuInputs);
    pad.buttons=DpadRight; // A goes up while the gameplay stick is still tilted.
    menu=r.Poll(Mode::Focus,pad,30);
    assert(menu.actions==Right);
    pad.buttons=0;
    assert(!r.Poll(Mode::Focus,pad,40).actions);
    pad.lx=pad.rx=0;
    r.Poll(Mode::Focus,pad,50);
    pad.ly=26000;
    assert(r.Poll(Mode::Focus,pad,60).actions==Up);
    assert(!r.Poll(Mode::Focus,pad,100).actions);
    assert(r.Poll(Mode::Focus,pad,380).actions==Up);
    pad.buttons=A|B;
    assert(r.Poll(Mode::Focus,pad,400).actions==Back);
    // Release each carried input independently; unrelated native controls stay live.
    r.Poll(Mode::Gameplay,pad,420);
    assert(r.Capture()==(A|B|LeftStick));
    pad.ly=2500; pad.buttons=B|X;
    r.Poll(Mode::Gameplay,pad,440);
    assert(r.Capture()==B);
    pad.buttons=0; r.Poll(Mode::Gameplay,pad,460);
    assert(!r.Capture());

    // A guide dismissal may include triggers, a non-navigation button and
    // a tilted stick in addition to the A used to select the mode.
    pad.buttons=A|X; pad.lt=240; pad.rx=-17000;
    r.Resume(Mode::Pointer,pad);
    assert((r.Capture()&(X|LeftTrigger))==(X|LeftTrigger));
    auto pointer=r.Poll(Mode::Pointer,pad,0);
    assert(!pointer.actions && !pointer.click && !pointer.pointerX);
    pad={}; r.Poll(Mode::Pointer,pad,20);
    pad.buttons=A|RB; pad.rx=22000;
    pointer=r.Poll(Mode::Pointer,pad,40);
    assert(pointer.click && pointer.wheel==-1 && pointer.pointerX==22000);
    pointer=r.Poll(Mode::Pointer,pad,60);
    assert(pointer.click && !pointer.wheel);
    pad.buttons=LB|DpadLeft;
    pointer=r.Poll(Mode::Pointer,pad,80);
    assert(!pointer.click && pointer.wheel==1 && pointer.pointerX<0);
    r={}; // Reconnect in focus mode while already pressing a key.
    pad.buttons=A; pad.rx=0;
    assert(!r.Poll(Mode::Focus,pad,100).actions);
    pad.buttons=0; r.Poll(Mode::Focus,pad,120);
    pad.buttons=A;
    assert(r.Poll(Mode::Focus,pad,140).actions==Open);
    // GMod's automatic menu leaves D-pad events for the game's binding
    // capture. The left stick still navigates and explicit modes own both.
    r={};
    pad={};
    r.Poll(Mode::Gameplay,pad,0,true);
    pad.buttons=DpadLeft;
    assert(!r.Poll(Mode::Gameplay,pad,100,true).actions);
    assert(!r.Poll(Mode::Focus,pad,200,true).actions);
    assert(!(r.Capture() & Directions));
    assert(!r.Poll(Mode::Focus,pad,600,true).actions);
    pad.lx=23000;
    assert(r.Poll(Mode::Focus,pad,620,true).actions==Right);
    pad={}; r.Poll(Mode::Focus,pad,640,true);
    pad.buttons=DpadUp;
    assert(r.Poll(Mode::Focus,pad,660).actions==Up);
    assert((r.Capture() & Directions)==Directions);
    r.Resume(Mode::Gameplay,pad);
    assert(!r.Poll(Mode::Focus,pad,680,true).actions && (r.Capture() & DpadUp));
    pad={}; r.Poll(Mode::Focus,pad,700,true);
    assert(!(r.Capture() & Directions));
    puts("Guest focus/pointer, digital/analog transfer and return to native play passed");
}
