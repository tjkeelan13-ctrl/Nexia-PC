#pragma once

#include "gh_presentation.h"
#include <functional>
#include <span>

namespace ghpresentation {

using Rgb8 = std::array<std::uint8_t, 3>;

struct RgbSurface {
    Extent extent;
    std::span<const Rgb8> pixels;
};

// Software reference for completed, tightly packed RGB views. Validate all
// surfaces before touching the output, which may not alias either input.
inline bool ComposeSplitRgb(Extent extent, std::span<Rgb8> output,
                            const std::array<RgbSurface, 2>& players,
                            Split split = Split::VerticalDivider)
{
    const auto count = [](Extent size) {
        return std::uint64_t{size.width} * size.height;
    };
    const auto first = players[0].extent;
    const auto second = players[1].extent;
    if (count(extent) != output.size() ||
        count(first) != players[0].pixels.size() ||
        count(second) != players[1].pixels.size() ||
        count(second) == 0 ||
        std::uint64_t{first.width} * second.height != std::uint64_t{second.width} * first.height)
        return false;
    const auto layout = SplitTwoPlayers(extent, first, split);
    if (!layout)
        return false;

    const std::less<const Rgb8*> less;
    for (const auto& player : players) {
        if (less(output.data(), player.pixels.data() + player.pixels.size()) &&
            less(player.pixels.data(), output.data() + output.size()))
            return false;
    }

    std::fill(output.begin(), output.end(), Rgb8{});
    for (std::size_t index = 0; index < players.size(); ++index) {
        const auto& [tile, view] = (*layout)[index];
        const auto& [source, pixels] = players[index];
        const double scaleX = source.width / view.width;
        const double scaleY = source.height / view.height;

        // Sample pixel centers in half-open rectangles. Bars and any odd
        // split pixel at the join retain the clear color.
        for (std::uint32_t y = tile.y; y < tile.y + tile.size.height; ++y) {
            const double dy = y + 0.5 - view.y;
            if (dy < 0 || dy >= view.height)
                continue;
            const auto row = std::min(static_cast<std::uint32_t>(dy * scaleY), source.height - 1);
            for (std::uint32_t x = tile.x; x < tile.x + tile.size.width; ++x) {
                const double dx = x + 0.5 - view.x;
                if (dx < 0 || dx >= view.width)
                    continue;
                const auto col = std::min(static_cast<std::uint32_t>(dx * scaleX), source.width - 1);
                output[std::size_t{y} * extent.width + x] = pixels[std::size_t{row} * source.width + col];
            }
        }
    }
    return true;
}

} // namespace ghpresentation
