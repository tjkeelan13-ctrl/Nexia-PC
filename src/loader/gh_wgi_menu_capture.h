// The UI Navigation Controller projects a gamepad into required and optional semantic buttons.
// Its bit layout differs from Windows.Gaming.Input.Gamepad's and from XInput's.
#pragma once
#include "gh_guest_menu.h"

namespace ghinput {
// XInput carries Menu, View and the stick clicks as individual digital buttons.
enum class NavXi : uint16_t { Menu = 0x10, View = 0x20, L3 = 0x40, R3 = 0x80 };

// Required and Optional are the SDK's RequiredUINavigationButtons and OptionalUINavigationButtons.
// Both the left stick and D-pad can generate the same required direction in a WGI reading.
// https://learn.microsoft.com/windows/uwp/gaming/ui-navigation-controller
template<class Required, class Optional>
constexpr void FilterNavigationReading(uint32_t capture, uint32_t& required, uint32_t& optional)
{
    if (capture & uint16_t(NavXi::Menu)) required &= ~uint32_t(Required::Menu);
    if (capture & uint16_t(NavXi::View)) required &= ~uint32_t(Required::View);
    if (capture & A) required &= ~uint32_t(Required::Accept);
    if (capture & B) required &= ~uint32_t(Required::Cancel);
    if (capture & (ghguestmenu::LeftStick | DpadUp))    required &= ~uint32_t(Required::Up);
    if (capture & (ghguestmenu::LeftStick | DpadDown))  required &= ~uint32_t(Required::Down);
    if (capture & (ghguestmenu::LeftStick | DpadLeft))  required &= ~uint32_t(Required::Left);
    if (capture & (ghguestmenu::LeftStick | DpadRight)) required &= ~uint32_t(Required::Right);

    if (capture & X) optional &= ~uint32_t(Optional::Context1);
    if (capture & Y) optional &= ~uint32_t(Optional::Context2);
    if (capture & uint16_t(NavXi::L3)) optional &= ~uint32_t(Optional::Context3);
    if (capture & uint16_t(NavXi::R3)) optional &= ~uint32_t(Optional::Context4);
    if (capture & ghguestmenu::LeftTrigger)  optional &= ~uint32_t(Optional::PageUp);
    if (capture & ghguestmenu::RightTrigger) optional &= ~uint32_t(Optional::PageDown);
    if (capture & LB) optional &= ~uint32_t(Optional::PageLeft);
    if (capture & RB) optional &= ~uint32_t(Optional::PageRight);
    if (capture & ghguestmenu::RightStick)
        optional &= ~(uint32_t(Optional::ScrollUp) | uint32_t(Optional::ScrollDown) |
                      uint32_t(Optional::ScrollLeft) | uint32_t(Optional::ScrollRight));
}
} // namespace ghinput
