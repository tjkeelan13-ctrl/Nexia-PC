#include "hud_pixels.h"
#include <cassert>
#include <cstdio>
#include <vector>

int main() {
    constexpr unsigned width = 960, height = 540;
    std::vector<unsigned char> pixels(size_t(width) * height * 4);
    auto put = [&](unsigned x, unsigned y, unsigned color) {
        auto* p = pixels.data() + (size_t(width) * y + x) * 4;
        p[0] = color >> 16; p[1] = color >> 8; p[2] = color; p[3] = 255;
    };
    auto check = [&](bool close, bool run, bool runSelected) {
        return nexiagl::HudPixelsPresent(pixels.data(), width, height, close, run, runSelected);
    };
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x)
            put(x, y, x < 130 && y > 400 ? 0x00ff00 : 0x0000ff);
    assert(!check(true, true, false)); // a perfectly valid raw GL frame, no HUD
    auto ink = [&](unsigned y) {
        for (unsigned x = 60; x < 140; ++x) put(x, y, 0xfafcff);
    };
    put(270, 432, 0x27779f); put(540, 432, 0x263d51);
    ink(116);
    assert(!check(true, true, false)); // heading alone cannot indicate status
    ink(206);
    assert(check(true, true, false) && !check(true, true, true));
    put(270, 432, 0x263d51); put(540, 432, 0x27779f);
    assert(check(true, true, true) && !check(true, true, false));
    put(270, 432, 0x101c2a); put(540, 432, 0x101c2a);
    assert(check(false, false, false) && !check(true, false, false));
    put(270, 432, 0x27779f);
    assert(check(true, false, false));
    assert(!nexiagl::HudPixelsPresent(nullptr, width, height, true, false, false));
    assert(!nexiagl::HudPixelsPresent(pixels.data(), width - 1, height, true, false, false));
    std::puts("HUD text, focus, result and bare-frame rejection passed.");
}
