// Portable menu policy for the Nexia PC Universal Input Engine.
#pragma once

#include "gh_json.h"

#include <array>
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
    A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000,
};

enum Action : uint8_t {
    Up = 1, Down = 2, Left = 4, Right = 8, Open = 16, Back = 32,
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
        if (!sample.connected) {
            Reset();
            return 0;
        }
        uint8_t active = CurrentActions(sample, bindings);
        if (!sampled) {
            sampled = true;
            blocked = active;
        }
        blocked &= active;
        active &= uint8_t(~blocked);
        uint8_t pulse = active & uint8_t(~held);

        constexpr std::array<Action, 4> directions{Up, Down, Left, Right};
        for (size_t i = 0; i < directions.size(); ++i) {
            const auto action = directions[i];
            if (!(active & action)) continue;
            auto& repeat = navigation[i];
            if (pulse & action) {
                repeat = {now, 320};
            } else if (now - repeat.lastPulse >= repeat.delay) {
                pulse |= action;
                repeat = {now, 140};
            }
        }
        held = active;
        return pulse;
    }

private:
    struct Repeat {
        uint32_t lastPulse = 0;
        uint32_t delay = 0;
    };
    std::array<Repeat, 4> navigation{};
    uint8_t held = 0;
    uint8_t blocked = 0;
    bool sampled = false;

    static uint8_t CurrentActions(PadSample sample, const MenuBindings& bindings)
    {
        const auto buttons = sample.buttons;
        uint8_t actions = 0;
        if (buttons & (DpadUp | DpadDown)) {
            if (!(buttons & DpadDown)) actions |= Up;
            if (!(buttons & DpadUp)) actions |= Down;
        } else if (bindings.stickNavigation) {
            if (sample.leftY > 16000) actions |= Up;
            if (sample.leftY < -16000) actions |= Down;
        }
        if (buttons & (DpadLeft | DpadRight)) {
            if (!(buttons & DpadRight)) actions |= Left;
            if (!(buttons & DpadLeft)) actions |= Right;
        } else if (bindings.stickNavigation) {
            if (sample.leftX < -16000) actions |= Left;
            if (sample.leftX > 16000) actions |= Right;
        }
        if (buttons & (A | bindings.openAlternate)) actions |= Open;
        if (buttons & (B | bindings.backAlternate)) actions |= Back;
        return actions;
    }
};

} // namespace ghinput
