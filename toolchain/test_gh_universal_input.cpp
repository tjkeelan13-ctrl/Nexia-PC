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
    // A shallow diagonal retains the held row instead of taking a second step.
    assert(menu.Poll({0, -20000, -20000, true}, defaultBindings, 1580) == 0);
    assert(menu.Poll({0, -27000, -20000, true}, defaultBindings, 1590) == Left);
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

    // D-pad and left stick produce the same four actions and repeat cadence.
    const struct { uint16_t button; int16_t x, y; Action expected; } cases[] = {
        {DpadUp, 0, 21000, Up}, {DpadDown, 0, -21000, Down},
        {DpadLeft, -21000, 0, Left}, {DpadRight, 21000, 0, Right}
    };
    for (const auto& input : cases) {
        MenuController digital, analog;
        digital.Poll(neutral, {}, 0);
        analog.Poll(neutral, {}, 0);
        const PadSample dpad{input.button, 0, 0, true}, stick{0, input.x, input.y, true};
        for (const uint32_t t : {1u, 320u, 321u, 460u, 461u}) {
            auto action = digital.Poll(dpad, {}, t);
            assert(analog.Poll(stick, {}, t) == action);
            assert(action == ((t == 1 || t == 321 || t == 461) ? input.expected : 0));
        }
    }

    // One clean cardinal at a diagonal. A held stick remains selected across
    // drift until it crosses the release threshold or another axis dominates.
    menu.Reset();
    menu.Poll(neutral, {}, 0);
    assert(menu.Poll({0, 13500, 1000, true}, {}, 10) == 0);
    assert(menu.Poll({0, 18000, 18000, true}, {}, 20) == Up);
    assert(menu.Poll({0, 19000, 17500, true}, {}, 25) == 0);
    assert(menu.Poll({0, 22000, 17500, true}, {}, 30) == Right);
    assert(menu.Poll({0, 11000, 0, true}, {}, 350) == Right);
    assert(menu.Poll({0, 5000, 0, true}, {}, 360) == 0);
    assert(menu.Poll({0, 0, -32768, true}, {}, 370) == Down);
    assert(menu.Poll({DpadLeft, 0, -32768, true}, {}, 380) == Left);
    assert(menu.Poll({DpadUp | DpadRight, 0, 0, true}, {}, 390) == Up);
    assert(menu.Poll({DpadUp | DpadDown, 0, 32767, true}, {}, 400) == 0);

    // Shoulders navigate tabs once per press. Conflicting shoulders and the
    // initial state of a newly opened or reconnected menu never switch tabs.
    menu.Reset();
    assert(menu.Poll({RB | A, 0, 0, true}, {}, 0) == 0);
    assert(menu.Poll(neutral, {}, 10) == 0);
    assert(menu.Poll({LB, 0, 0, true}, {}, 20) == PreviousTab);
    assert(menu.Poll({LB, 0, 0, true}, {}, 5000) == 0);
    assert(menu.Poll({RB, 0, 0, true}, {}, 5010) == NextTab);
    menu.Poll(neutral, {}, 5020);
    assert(menu.Poll({LB | RB, 0, 0, true}, {}, 5040) == 0);
    assert(menu.Poll({RB, 0, 0, true}, {}, 5050) == 0);
    assert(menu.PollButtons({A | B | DpadUp, 0, 0, true}, {}, 5060) == B);
    menu.PollButtons({}, {}, 5100);
    assert(menu.PollButtons({A | X | LB, 0, 19000, true}, {}, 5120) == 0);
    assert(menu.PollButtons({A | X | LB, 0, 18000, true}, {}, 5500) == 0);
    menu.Poll(neutral, {}, 5530);
    assert(menu.PollButtons({X | LB, 0, 0, true}, {}, 5550) == (X | LB));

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
    assert(menuTwo.Poll(alternate, playerTwo, 10) == Back);
    assert(menuOne.Poll(alternate, playerOne, 500) == 0);
    assert(menuTwo.Poll(alternate, playerTwo, 500) == Up);
    assert(menuOne.Poll({A | B, 0, 0, true}, playerOne, 510) == Back);
    assert(menuOne.Poll(neutral, playerOne, 520) == 0);
    assert(menuOne.Poll({A, 0, 0, true}, playerOne, 530) == Open);

    std::puts("Universal Input Engine menu policy passed");
}
