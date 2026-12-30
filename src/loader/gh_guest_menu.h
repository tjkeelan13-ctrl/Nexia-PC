// Controller ownership for a running game's keyboard menus and optional pointer.
#pragma once

#include "gh_universal_input.h"
#include <cmath>

namespace ghguestmenu {

enum class Mode { Gameplay, Focus, Pointer };

// Low bits mirror XInput. The high bits identify whole analog controls, so a
// tilted stick cannot start movement in a different input context until centered.
constexpr uint32_t LeftStick = 1u << 16, RightStick = 1u << 17;
constexpr uint32_t LeftTrigger = 1u << 18, RightTrigger = 1u << 19;
constexpr uint16_t Directions = ghinput::DpadUp | ghinput::DpadDown | ghinput::DpadLeft | ghinput::DpadRight;
constexpr uint32_t MenuInputs = Directions | ghinput::A | ghinput::B | ghinput::LB | ghinput::RB | LeftStick | RightStick;

struct Sample {
    uint16_t buttons{};
    int16_t lx{}, ly{}, rx{}, ry{};
    uint8_t lt{}, rt{};
    uint32_t Held() const {
        // Release below the precision pointer's deadzone, including when a
        // thumb moves directly from one side of the stick to the other.
        const auto tilted = [](int x,int y) { return std::hypot(double(x),double(y)) > 3000; };
        return buttons | (tilted(lx,ly) ? LeftStick : 0) | (tilted(rx,ry) ? RightStick : 0) |
            (lt > 30 ? LeftTrigger : 0) | (rt > 30 ? RightTrigger : 0);
    }
};

struct Commands {
    uint8_t actions{};
    bool click{};
    int pointerX{}, pointerY{};
    int wheel{};
};

class Router {
public:
    Mode Current() const { return mode; }
    uint32_t Capture() const { return carry | (mode == Mode::Gameplay ? 0 : menuInputs); }

    void Resume(Mode next, const Sample& sample) {
        carry = previous = sample.Held();
        menuInputs = MenuInputs;
        mode = next;
        sampled = true;
        directions.Reset();
        directions.Poll({0,0,0,true},{},0);
    }

    Commands Poll(Mode next, const Sample& s, uint32_t now, bool profileDpad=false) {
        // A game can use its normal directional bindings even in a keyboard
        // binding dialog. Keep these out of both repeat and transition carry.
        // A direction held at guide dismissal still needs a physical release.
        menuInputs = profileDpad ? MenuInputs & ~uint32_t(Directions) : MenuInputs;
        const uint32_t held = s.Held();
        if (next != mode || !sampled) {
            // A fresh press that revealed an automatic menu can navigate it.
            // Anything already held belongs to the preceding context.
            carry |= held & (sampled ? previous : held) & menuInputs;
            directions.Reset();
            directions.Poll({0,0,0,true},{},now);
        }
        carry &= held;
        mode = next;
        sampled = true;
        previous = held;
        Commands out{};
        if (mode == Mode::Gameplay) return out;
        const uint16_t buttons = uint16_t(s.buttons & ~carry & menuInputs);
        const int16_t x = carry & LeftStick ? 0 : s.lx, y = carry & LeftStick ? 0 : s.ly;
        out.actions = directions.Poll({buttons,x,y,true},{},now);
        if (mode == Mode::Pointer) {
            const int rx = carry & RightStick ? 0 : s.rx, ry = carry & RightStick ? 0 : s.ry;
            // D-pad provides a precise, slow alternative to either stick.
            if (buttons & Directions) {
                out.pointerX = 15000 * (int(bool(buttons & ghinput::DpadRight)) - int(bool(buttons & ghinput::DpadLeft)));
                out.pointerY = 15000 * (int(bool(buttons & ghinput::DpadUp)) - int(bool(buttons & ghinput::DpadDown)));
            } else if (std::hypot(double(rx),double(ry)) > 3000) {
                out.pointerX = rx; out.pointerY = ry;
            } else { out.pointerX = x; out.pointerY = y; }
            out.click = (buttons & ghinput::A) && !(buttons & ghinput::B);
            if (out.actions & ghinput::PreviousTab) out.wheel = 1;
            if (out.actions & ghinput::NextTab) out.wheel = -1;
        }
        return out;
    }
private:
    Mode mode = Mode::Gameplay;
    uint32_t carry{}, previous{}, menuInputs{MenuInputs};
    bool sampled{};
    ghinput::MenuController directions;
};

} // namespace ghguestmenu
