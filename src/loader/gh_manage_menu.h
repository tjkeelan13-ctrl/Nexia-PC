// Available controller actions on the local browser and remote phone pages.
#pragma once
#include "gh_dialog_focus.h"
#include <array>

namespace ghmanage {
enum class Action { None, TurnOn, TurnOff, Remote, Pair, ForgetBrowsers, ForgetPhones, StopPairing, Back };

struct Choices {
    std::array<Action, 3> rows{};
    int count = 0;
    void Add(Action action) { rows[count++] = action; }
    bool operator==(const Choices&) const = default;
};

inline Choices Browsers(bool on, bool paired, bool remote) {
    Choices options;
    options.Add(on ? Action::TurnOff : Action::TurnOn);
    if (paired) options.Add(Action::ForgetBrowsers);
    if (remote) options.Add(Action::Remote);
    return options;
}

inline Choices Phones(bool on, bool pairing, bool paired) {
    Choices options;
    if (!on) options.Add(Action::TurnOn);
    else if (pairing) options.Add(Action::StopPairing);
    else {
        options.Add(Action::Pair);
        if (paired) options.Add(Action::ForgetPhones);
        options.Add(Action::TurnOff);
    }
    return options;
}

inline const wchar_t* Label(Action action) {
    switch (action) {
    case Action::TurnOn: return L"Turn on";
    case Action::TurnOff: return L"Turn off";
    case Action::Remote: return L"Manage from anywhere";
    case Action::Pair: return L"Pair a phone";
    case Action::ForgetBrowsers: return L"Forget browsers";
    case Action::ForgetPhones: return L"Forget phones";
    case Action::StopPairing: return L"Stop pairing";
    default: return L"";
    }
}

class Menu {
    Choices visible;
    ghdialog::Focus focus;
public:
    int Row() const { return focus.Row(); }
    Action Input(const Choices& choices, uint8_t keys) {
        if (keys & ghinput::Back) return Action::Back;
        if (visible != choices) {
            visible = choices;
            focus = {};
            // Paint changed pairing state before accepting a selection for a different action.
            return Action::None;
        }
        if (focus.Apply(keys, choices.count) == ghdialog::Command::Select)
            return choices.rows[focus.Row()];
        return Action::None;
    }
};
}
