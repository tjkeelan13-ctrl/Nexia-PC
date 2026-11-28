#include "gh_universal_input.h"

#include <cassert>
#include <cstdio>
#include <limits>

using namespace ghinput;

int main()
{
    MenuBindings defaultBindings;
    const PadSample neutral{0, 0, 0, true};
    MenuController menu;
    const PadSample heldOnEntry{DpadDown | A, 0, -20000, true};
    assert(menu.Poll(heldOnEntry, defaultBindings, 0) == 0);
    assert(menu.Poll(heldOnEntry, defaultBindings, 1000) == 0);
    assert(menu.Poll(neutral, defaultBindings, 1050) == 0);
    assert(menu.Poll(heldOnEntry, defaultBindings, 1100) == (Down | Open));
    assert(menu.Poll(heldOnEntry, defaultBindings, 1419) == 0);
    assert(menu.Poll(heldOnEntry, defaultBindings, 1420) == Down);
    assert(menu.Poll(heldOnEntry, defaultBindings, 1559) == 0);
    assert(menu.Poll(heldOnEntry, defaultBindings, 1560) == Down);
    assert(menu.Poll({0, -20000, -20000, true}, defaultBindings, 1580) == Left);
    assert(menu.Poll({0, 0, 0, false}, defaultBindings, 1600) == 0);
    assert(menu.Poll(heldOnEntry, defaultBindings, 1610) == 0);
    assert(menu.Poll(neutral, defaultBindings, 1620) == 0);
    assert(menu.Poll({DpadUp, 0, -20000, true}, defaultBindings, 1630) == Up);
    assert(menu.Poll({DpadUp | DpadDown, 0, -20000, true}, defaultBindings, 1640) == 0);

    // The repeat clock uses GetTickCount-sized arithmetic across wraparound.
    menu.Reset();
    const uint32_t start = std::numeric_limits<uint32_t>::max() - 200;
    assert(menu.Poll(neutral, defaultBindings, start - 1) == 0);
    assert(menu.Poll({DpadUp, 0, 0, true}, defaultBindings, start) == Up);
    assert(menu.Poll({DpadUp, 0, 0, true}, defaultBindings, 118) == 0);
    assert(menu.Poll({DpadUp, 0, 0, true}, defaultBindings, 119) == Up);

    assert(ProfileFileName({AppSource::Steam, 220, 1}) == L"steam-220-p1.json");
    assert(ProfileFileName({AppSource::Steam, 220, 2}) == L"steam-220-p2.json");
    assert(ProfileFileName({AppSource::Local, 220, 1}) == L"local-220-p1.json");
    assert(ProfileFileName({AppSource::Steam, 4000, 1}) == L"steam-4000-p1.json");
    assert(ProfileFileName({AppSource::Steam, 220, 3}).empty());
    assert(ProfileFileName({AppSource::Steam, 0, 1}).empty());
    MenuBindings playerOne, playerTwo;
    assert(ParseMenuBindings(R"({"schema":"nexia.menu-input/1","openAlternate":"X","backAlternate":"Y","stickNavigation":false})", playerOne));
    assert(ParseMenuBindings(R"({"schema":"nexia.menu-input/1","openAlternate":"Y","backAlternate":"X"})", playerTwo));
    assert(!ParseMenuBindings(R"({"schema":"nexia.menu-input/1","openAlternate":"X","backAlternate":"X"})", playerOne));
    assert(!ParseMenuBindings(R"({"schema":"nexia.menu-input/1","openAlternate":"A"})", playerOne));
    assert(!ParseMenuBindings(R"({"schema":"nexia.menu-input/1","stickNavigation":1})", playerOne));
    assert(!ParseMenuBindings(R"({"schema":"nexia.menu-input/1","stickNavigation":true,"stickNavigation":false})", playerOne));
    assert(!ParseMenuBindings(R"({"schema":"nexia.menu-input/2"})", playerOne));
    assert(!ParseMenuBindings(std::string(MaxProfileBytes + 1, ' '), playerOne));
    assert(!ParseMenuBindings("", playerOne));
    assert(playerOne.openAlternate == X && playerOne.backAlternate == Y && !playerOne.stickNavigation);

    MenuController menuOne, menuTwo;
    assert(menuOne.Poll(neutral, playerOne, 0) == 0);
    assert(menuTwo.Poll(neutral, playerTwo, 0) == 0);
    const PadSample alternate{X, 22000, 24000, true};
    assert(menuOne.Poll(alternate, playerOne, 10) == Open);
    assert(menuTwo.Poll(alternate, playerTwo, 10) == (Up | Right | Back));
    assert(menuOne.Poll(alternate, playerOne, 500) == 0);
    assert(menuTwo.Poll(alternate, playerTwo, 500) == (Up | Right));
    assert(menuOne.Poll({A | B, 0, 0, true}, playerOne, 510) == Back);
    assert(menuOne.Poll(neutral, playerOne, 520) == 0);
    assert(menuOne.Poll({A, 0, 0, true}, playerOne, 530) == Open);

    std::puts("Universal Input Engine menu policy passed");
}
