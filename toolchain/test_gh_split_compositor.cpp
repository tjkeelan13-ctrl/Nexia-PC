#include "gh_split_compositor.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <string_view>
#include <vector>

using namespace ghpresentation;

static constexpr Rgb8 Black{};
static constexpr Rgb8 Red{255, 18, 24};
static constexpr Rgb8 Green{12, 255, 68};
static constexpr Rgb8 Blue{36, 48, 250};
static constexpr Rgb8 Gold{247, 176, 22};
static constexpr std::array<Rgb8, 8> Left{
    Red, Green, Blue, Gold,
    Gold, Blue, Green, Red
};
static constexpr std::array<Rgb8, 2> Right{Blue, Green};
static constexpr std::array<RgbSurface, 2> Fixtures{
    RgbSurface{{4, 2}, Left}, RgbSurface{{2, 1}, Right}
};

static void TestLayouts()
{
    // Each shape must retain its scale on both axes. Distinct sources and
    // alternating colors catch blitting the same frame, clipping, and smearing.
    std::array<Rgb8, 16 * 8> output;
    output.fill(Gold);
    assert(ComposeSplitRgb({16, 8}, output, Fixtures));
    for (std::size_t y = 0; y < 8; ++y) {
        for (std::size_t x = 0; x < 16; ++x) {
            Rgb8 expected = Black;
            if (y >= 2 && y < 6)
                expected = x < 8 ? Left[(y - 2) / 2 * 4 + x / 2] : Right[(x - 8) / 4];
            assert(output[y * 16 + x] == expected);
        }
    }

    output.fill(Gold);
    assert(ComposeSplitRgb({16, 8}, output, Fixtures, Split::HorizontalDivider));
    for (std::size_t y = 0; y < 8; ++y) {
        for (std::size_t x = 0; x < 16; ++x) {
            Rgb8 expected = Black;
            if (x >= 4 && x < 12)
                expected = y < 4 ? Left[y / 2 * 4 + (x - 4) / 2] : Right[(x - 4) / 4];
            assert(output[y * 16 + x] == expected);
        }
    }
}

static void TestOddOutputs()
{
    std::array<Rgb8, 17 * 9> output;
    output.fill(Gold);
    assert(ComposeSplitRgb({17, 9}, output, Fixtures));
    for (std::size_t y = 0; y < 9; ++y) {
        for (std::size_t x = 0; x < 17; ++x) {
            Rgb8 expected = Black;
            if (y >= 2 && y < 6 && x != 8)
                expected = x < 8 ? Left[(y - 2) / 2 * 4 + x / 2] : Right[(x - 9) / 4];
            assert(output[y * 17 + x] == expected);
        }
    }

    output.fill(Gold);
    assert(ComposeSplitRgb({17, 9}, output, Fixtures, Split::HorizontalDivider));
    for (std::size_t y = 0; y < 9; ++y) {
        for (std::size_t x = 0; x < 17; ++x) {
            Rgb8 expected = Black;
            if (x >= 4 && x < 12 && y != 4)
                expected = y < 4 ? Left[y / 2 * 4 + (x - 4) / 2] : Right[(x - 4) / 4];
            assert(output[y * 17 + x] == expected);
        }
    }
}

static void TestDownscale()
{
    std::array<Rgb8, 4 * 2> output;
    assert(ComposeSplitRgb({4, 2}, output, Fixtures));
    constexpr std::array<Rgb8, 8> expected{
        Green, Gold, Blue, Green,
        Black, Black, Black, Black
    };
    assert(output == expected);
}

static void TestInvalidSurfaces()
{
    std::array<Rgb8, 8> output;
    output.fill(Gold);
    assert(!ComposeSplitRgb({5, 2}, output, Fixtures));
    assert(!ComposeSplitRgb({1, 8}, output, Fixtures));

    auto invalid = Fixtures;
    invalid[0].pixels = invalid[0].pixels.first(7);
    assert(!ComposeSplitRgb({4, 2}, output, invalid));
    invalid = Fixtures;
    invalid[1].extent = {1, 2};
    assert(!ComposeSplitRgb({4, 2}, output, invalid));
    invalid = Fixtures;
    invalid[1] = {{0, 1}, {}};
    assert(!ComposeSplitRgb({4, 2}, output, invalid));
    invalid = Fixtures;
    invalid[1].pixels = std::span{output}.subspan(2, 2);
    assert(!ComposeSplitRgb({4, 2}, output, invalid));
    for (const auto& pixel : output)
        assert(pixel == Gold);
}

static std::vector<Rgb8> GenerateScene(Extent extent, Rgb8 ground, Rgb8 marker)
{
    std::vector<Rgb8> pixels(std::size_t{extent.width} * extent.height);
    const int unit = static_cast<int>(extent.height / 18);
    for (int y = 0; y < static_cast<int>(extent.height); ++y) {
        for (int x = 0; x < static_cast<int>(extent.width); ++x) {
            const int dx = x - static_cast<int>(extent.width / 2);
            const int dy = y - static_cast<int>(extent.height / 2);
            const int radius = 5 * unit;
            Rgb8& pixel = pixels[static_cast<std::size_t>(y) * extent.width + x];
            pixel = dx * dx + dy * dy < radius * radius ? marker : ground;
            if (x % (4 * unit) == 0 || y % (4 * unit) == 0) {
                for (auto& channel : pixel)
                    channel = (channel + 255) / 2;
            }
        }
    }
    return pixels;
}

static bool RenderPreview(Split split, const char* path)
{
    constexpr Extent canvas{970, 546};
    constexpr Extent first{320, 180}, second{160, 90};
    const auto firstScene = GenerateScene(first, {18, 56, 84}, {85, 215, 239});
    const auto secondScene = GenerateScene(second, {82, 25, 48}, {249, 173, 67});
    std::vector<Rgb8> image(std::size_t{canvas.width} * canvas.height);
    if (!ComposeSplitRgb(canvas, image, {{{first, firstScene}, {second, secondScene}}}, split))
        return false;

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << "P6\n" << canvas.width << ' ' << canvas.height << "\n255\n";
    static_assert(sizeof(Rgb8) == 3);
    out.write(reinterpret_cast<const char*>(image.data()),
              static_cast<std::streamsize>(image.size() * sizeof(Rgb8)));
    out.close();
    return static_cast<bool>(out);
}

int main(int argc, char** argv)
{
    TestLayouts();
    TestOddOutputs();
    TestDownscale();
    TestInvalidSurfaces();
    std::puts("Split-screen pixel checks passed.");
    if (argc == 1)
        return 0;

    if ((argc == 3 || argc == 4) && std::string_view{argv[1]} == "--render") {
        const std::string_view layout = argc == 4 ? argv[3] : "vertical";
        if (layout == "vertical" || layout == "horizontal") {
            const Split split = layout == "vertical" ? Split::VerticalDivider : Split::HorizontalDivider;
            if (RenderPreview(split, argv[2]))
                return 0;
            std::fputs("Could not render preview to the requested path.\n", stderr);
            return 1;
        }
    }
    std::fputs("Usage: test_gh_split_compositor [--render output.ppm [vertical|horizontal]]\n", stderr);
    return 2;
}
