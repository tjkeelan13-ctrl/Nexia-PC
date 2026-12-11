// Navigation state only. Switching tabs never opens a tool or performs I/O.
#pragma once
#include "gh_universal_input.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace ghsettings {
enum class Tab { Display, Controls, Diagnostics };
enum class Action { None, Theme, TextSize, Appearance, Bindings, Sounds, Reports, Memory, Close, ApplyChoice };
inline constexpr std::array<const wchar_t*, 3> TabNames{L"Appearance", L"Controls", L"Diagnostics"};
inline constexpr std::array<const wchar_t*, 5> TextSizes{L"Theme default", L"80%", L"100%", L"120%", L"140%"};
inline constexpr float TextScales[]{0.f,.8f,1.f,1.2f,1.4f};

class Menu {
    bool reports_, memory_, sounds_;
public:
    Tab tab;
    int row = 0, choice = 0;
    bool dropdown = false;
    Menu(bool reports, bool memory, Tab initial = Tab::Display, bool sounds = false)
        : reports_(reports), memory_(memory), sounds_(sounds), tab(initial) {
        if (tab == Tab::Diagnostics && Tabs() < 3) tab = Tab::Display;
    }
    int Tabs() const { return reports_ || memory_ ? 3 : 2; }
    int Count() const {
        if (tab == Tab::Display) return 3;
        if (tab == Tab::Controls) return 1 + int(sounds_);
        return int(reports_) + int(memory_);
    }
    Action At(int index) const {
        if (index < 0 || index >= Count()) return Action::None;
        if (tab == Tab::Controls) return index == 0 ? Action::Bindings : Action::Sounds;
        if (tab == Tab::Diagnostics) return (reports_ && index == 0) ? Action::Reports : Action::Memory;
        constexpr Action appearance[]{Action::Theme, Action::TextSize, Action::Appearance};
        return appearance[index];
    }
    void StepTab(int d) {
        tab = static_cast<Tab>((int(tab)+Tabs()+d)%Tabs());
        row = choice = 0;
        dropdown = false;
    }
    Action Input(uint8_t keys, int choices, int activeChoice) {
        if (keys & ghinput::Back) {
            if (!dropdown) return Action::Close;
            dropdown = false;
            return Action::None;
        }
        if (keys & (ghinput::PreviousTab | ghinput::NextTab)) {
            const int step = bool(keys & ghinput::NextTab) - bool(keys & ghinput::PreviousTab);
            if (step) StepTab(step);
            return Action::None;
        }
        if (!dropdown && (bool(keys & ghinput::Left) != bool(keys & ghinput::Right))) {
            StepTab(keys & ghinput::Right ? 1 : -1);
            return Action::None;
        }
        int& picked = dropdown ? choice : row;
        const int total = dropdown ? choices : Count();
        const int step = int(bool(keys & ghinput::Down)) - int(bool(keys & ghinput::Up));
        if (step) {
            picked = std::clamp(picked+step, 0, (std::max)(0,total-1));
            return Action::None;
        }
        if (!(keys & ghinput::Open) || total <= 0) return Action::None;
        if (dropdown) { dropdown = false; return Action::ApplyChoice; }
        const Action selected = At(row);
        if ((selected == Action::Theme || selected == Action::TextSize) && choices > 0) {
            choice = std::clamp(activeChoice, 0, choices-1);
            dropdown = true;
            return Action::None;
        }
        return selected;
    }
};

inline const wchar_t* Name(Action a) {
    switch (a) {
    case Action::Theme: return L"Theme";
    case Action::TextSize: return L"Text size";
    case Action::Appearance: return L"Customize appearance";
    case Action::Sounds: return L"Dashboard sounds";
    case Action::Bindings: return L"Controller bindings";
    case Action::Reports: return L"Crash reports";
    case Action::Memory: return L"Memory experiment";
    default: return L"";
    }
}
}
