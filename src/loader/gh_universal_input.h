// Portable menu policy for the Nexia PC Universal Input Engine.
#pragma once

#include "gh_json.h"

#include <cstdlib>
#include <cstdint>
#include <string_view>

namespace ghinput {

enum class AppSource { Steam, Local };

struct ProfileScope {
    AppSource source;
    uint32_t app;
    uint8_t player;
};

inline std::wstring ProfileFileName(ProfileScope scope)
{
    if (!scope.app || scope.player < 1 || scope.player > 2) return {};
    return (scope.source == AppSource::Steam ? L"steam-" : L"local-") +
        std::to_wstring(scope.app) + L"-p" + std::to_wstring(scope.player) + L".json";
}

// The Windows adapter checks these values against its XInput constants.
enum Button : uint16_t {
    DpadUp = 0x0001, DpadDown = 0x0002, DpadLeft = 0x0004, DpadRight = 0x0008,
    LB = 0x0100, RB = 0x0200,
    A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000,
};

enum Action : uint8_t {
    Up = 1, Down = 2, Left = 4, Right = 8, Open = 16, Back = 32, PreviousTab = 64, NextTab = 128,
};

struct MenuBindings {
    uint16_t openAlternate = 0;
    uint16_t backAlternate = 0;
    bool stickNavigation = true;
};

inline constexpr size_t MaxProfileBytes = 1024;

inline bool ParseMenuBindings(std::string_view data, MenuBindings& result)
{
    if (data.empty() || data.size() > MaxProfileBytes) return false;
    ghjson::Value root;
    std::string error;
    if (!ghjson::Parser::Parse(data.data(), data.size(), root, error) || !root.isObj())
        return false;
    const auto* schema = root.get("schema");
    if (!schema || !schema->isStr() || schema->s != "nexia.menu-input/1") return false;

    MenuBindings bindings;
    auto readAlternate = [&](const char* name, uint16_t& button) {
        const auto* value = root.get(name);
        if (!value) return true;
        if (!value->isStr()) return false;
        if (value->s == "X") button = X;
        else if (value->s == "Y") button = Y;
        else return false;
        return true;
    };
    if (!readAlternate("openAlternate", bindings.openAlternate) ||
        !readAlternate("backAlternate", bindings.backAlternate) ||
        (bindings.openAlternate && bindings.openAlternate == bindings.backAlternate))
        return false;
    if (const auto* stick = root.get("stickNavigation")) {
        if (!stick->isBool()) return false;
        bindings.stickNavigation = stick->b;
    }
    result = bindings;
    return true;
}

struct PadSample {
    uint16_t buttons;
    int16_t leftX;
    int16_t leftY;
    bool connected;
};

// One controller instance belongs to one player in one menu context. Reset on
// page entry and disconnect so a held button cannot activate a new page.
class MenuController {
public:
    void Reset() { *this = {}; }

    uint8_t Poll(PadSample sample, const MenuBindings& bindings, uint32_t now)
    {
        return Actions(PollButtons(sample, bindings, now));
    }

    static uint8_t Actions(uint16_t buttons)
    {
        uint8_t actions = buttons & Directions;
        if (buttons & A) actions |= Open;
        if (buttons & B) actions |= Back;
        if (buttons & LB) actions |= PreviousTab;
        if (buttons & RB) actions |= NextTab;
        return actions;
    }

    // Raw XInput button positions allow existing screens to retain their
    // contextual X/Y/View/Menu shortcuts. Only navigation directions repeat.
    uint16_t PollButtons(PadSample sample, const MenuBindings& bindings, uint32_t now)
    {
        if (!sample.connected) {
            Reset();
            return 0;
        }

        const uint16_t raw = sample.buttons;
        if (!sampled) {
            sampled = true;
            blocked = raw;
            blockedStick = StickDirection(sample) != 0;
        }
        blocked &= raw;
        uint16_t active = raw & ~blocked;
        const uint16_t digital = active & Directions;
        active &= ~Directions;
        stick = StickDirection(sample);
        if (!stick) blockedStick = false;
        // The physical D-pad always wins, including when its opposing inputs
        // cancel. A secondary axis must never move a second tile in one poll.
        uint16_t direction = digital ? DigitalDirection(digital) : 0;
        if (!(raw & Directions) && bindings.stickNavigation && !blockedStick)
            direction = stick;
        if (active & bindings.openAlternate) active = (active & ~bindings.openAlternate) | A;
        if (active & bindings.backAlternate) active = (active & ~bindings.backAlternate) | B;
        active |= direction;
        uint16_t pulse = active & ~held;
        if (direction && !(held & direction)) {
            lastStep = now;
            delay = 320;
        } else if (direction && now - lastStep >= delay) {
            pulse |= direction;
            lastStep = now;
            delay = 140;
        }
        held = active;
        if ((active & (LB | RB)) == (LB | RB)) pulse &= ~(LB | RB);
        // Simultaneously cancelling a dialog must not confirm its selection.
        return (pulse & B) ? uint16_t(B) : pulse;
    }

private:
    static constexpr uint16_t Directions = DpadUp | DpadDown | DpadLeft | DpadRight;
    uint16_t held = 0, blocked = 0, stick = 0;
    uint32_t lastStep = 0, delay = 0;
    bool sampled = false, blockedStick = false;

    uint16_t DigitalDirection(uint16_t bits) const
    {
        if ((bits & (DpadUp | DpadDown)) == (DpadUp | DpadDown))
            bits &= ~(DpadUp | DpadDown);
        if ((bits & (DpadLeft | DpadRight)) == (DpadLeft | DpadRight))
            bits &= ~(DpadLeft | DpadRight);
        if (const uint16_t current = bits & held & Directions) return current;
        return (bits & (DpadUp | DpadDown)) ? (bits & (DpadUp | DpadDown)) : bits;
    }

    uint16_t StickDirection(PadSample sample) const
    {
        // Hysteresis around neutral and the diagonal prevents repeated focus
        // changes when the player holds a thumb at either threshold.
        constexpr int engage = 14000, release = 10000, switchMargin = 2500;
        const int x = sample.leftX, y = sample.leftY;
        const int ax = std::abs(x), ay = std::abs(y);
        const uint16_t horizontal = x < 0 ? DpadLeft : DpadRight;
        const uint16_t vertical = y < 0 ? DpadDown : DpadUp;
        if (stick == horizontal && ax >= release && ay <= ax + switchMargin) return horizontal;
        if (stick == vertical && ay >= release && ax <= ay + switchMargin) return vertical;
        if (ax < engage && ay < engage) return 0;
        return ay >= ax ? vertical : horizontal;
    }
};

} // namespace ghinput
