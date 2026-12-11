// Fixed 960 x 540 qualification HUD. Verify the rendered image carries text
// and the expected focus state before recording a "visible" checkpoint.
#pragma once
#include <stddef.h>

namespace nexiagl {
inline bool HudPixelsPresent(const unsigned char* rgba, unsigned width, unsigned height,
                             bool hasClose, bool hasRun, bool runSelected) {
    if (!rgba || width != 960 || height != 540 || (hasRun && !hasClose)) return false;
    auto pixel = [&](unsigned x, unsigned y) { return rgba + 4 * (size_t(y) * width + x); };

    // Count light ink in the title and status text, tolerating variation in
    // antialiasing. Neither primary in the green/blue preview can count as ink.
    auto hasInk = [&](unsigned top, unsigned bottom) {
        unsigned count = 0;
        for (unsigned y = top; y < bottom; y += 2) {
            for (unsigned x = 54; x < 908; x += 2) {
                const auto* p = pixel(x, y);
                if (p[0] >= 185 && p[1] >= 185 && p[2] >= 185 && p[3] == 255 &&
                    ++count >= 24) return true;
            }
        }
        return false;
    };
    if (!hasInk(104, 167) || !hasInk(184, 262)) return false;

    // Interior swatches to the right of the button labels. Compare RGBA after
    // the canvas channel conversion, so swapped red/blue cannot pass.
    auto matches = [&](unsigned x, unsigned rgb) {
        const auto* p = pixel(x, 432);
        for (unsigned channel = 0; channel < 3; ++channel) {
            const int expected = int((rgb >> (16 - 8 * channel)) & 255);
            const int delta = int(p[channel]) - expected;
            if (delta < -5 || delta > 5) return false;
        }
        return p[3] == 255;
    };
    constexpr unsigned background = 0x101C2A, idle = 0x263D51, focus = 0x27779F;
    const bool focusRun = hasRun && runSelected;
    const unsigned closeColor = !hasClose ? background : focusRun ? idle : focus;
    const unsigned runColor = !hasRun ? background : focusRun ? focus : idle;
    return matches(270, closeColor) && matches(540, runColor);
}
} // namespace nexiagl
