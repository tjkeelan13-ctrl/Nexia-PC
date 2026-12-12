#include "gh_presentation.h"
#include "gh_quick_performance.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace ghpresentation;

static bool Close(double actual, double expected)
{
    return std::abs(actual - expected) <= 1e-7;
}

static void CheckFit(const PlayerView& view, Extent projection)
{
    const auto& tile = view.tile;
    const auto& content = view.content;
    assert(content.x >= tile.x);
    assert(content.y >= tile.y);
    assert(content.width > 0 && content.height > 0);
    assert(content.width <= tile.size.width && content.height <= tile.size.height);
    assert(Close(content.x - tile.x, (tile.size.width - content.width) / 2));
    assert(Close(content.y - tile.y, (tile.size.height - content.height) / 2));
    assert(Close(content.width / content.height,
                 static_cast<double>(projection.width) / projection.height));
}

static void TestSplit()
{
    const auto sideBySide = SplitTwoPlayers({1920, 1080}, {1920, 1080});
    assert(sideBySide);
    assert((*sideBySide)[0].tile.x == 0 && (*sideBySide)[1].tile.x == 960);
    assert((*sideBySide)[0].tile.size.height == 1080);
    assert((*sideBySide)[0].content.y == 270);
    assert((*sideBySide)[1].content.width == 960 && (*sideBySide)[1].content.height == 540);

    const auto stacked = SplitTwoPlayers({1920, 1080}, {1920, 1080}, Split::HorizontalDivider);
    assert(stacked);
    assert((*stacked)[0].tile.y == 0 && (*stacked)[1].tile.y == 540);
    assert((*stacked)[0].tile.size.width == 1920);
    assert((*stacked)[0].content.x == 480);
    assert((*stacked)[1].content.width == 960 && (*stacked)[1].content.height == 540);

    constexpr auto maxSize = std::numeric_limits<std::uint32_t>::max();
    for (const auto output : {Extent{1921, 1081}, Extent{1081, 1921}, Extent{3440, 1440},
                              Extent{2, 2}, Extent{maxSize, maxSize}}) {
        for (const auto projection : {Extent{4, 3}, Extent{16, 9}, Extent{9, 16},
                                       Extent{maxSize, maxSize}}) {
            for (const auto split : {Split::VerticalDivider, Split::HorizontalDivider}) {
                const auto layout = SplitTwoPlayers(output, projection, split);
                assert(layout);
                const auto& [first, second] = *layout;
                assert(first.tile.size.width == second.tile.size.width);
                assert(first.tile.size.height == second.tile.size.height);
                assert(first.content.width == second.content.width);
                assert(first.content.height == second.content.height);
                CheckFit(first, projection);
                CheckFit(second, projection);

                if (split == Split::VerticalDivider) {
                    assert(second.tile.x - first.tile.size.width == output.width % 2);
                    assert(second.tile.x + second.tile.size.width == output.width);
                } else {
                    assert(second.tile.y - first.tile.size.height == output.height % 2);
                    assert(second.tile.y + second.tile.size.height == output.height);
                }
            }
        }
    }

    assert(!SplitTwoPlayers({0, 1080}, {16, 9}));
    assert(!SplitTwoPlayers({1920, 0}, {16, 9}));
    assert(!SplitTwoPlayers({1920, 1080}, {16, 0}));
    assert(!SplitTwoPlayers({1, 1080}, {16, 9}));
    assert(!SplitTwoPlayers({1920, 1}, {16, 9}, Split::HorizontalDivider));
}

static void TestCadence()
{
    FrameCadence cadence;
    assert(!cadence.Statistics());
    assert(cadence.Observe(10, 0));
    assert(!cadence.Statistics());
    assert(!cadence.Observe(10, 8'333)); // Same frame on the next display refresh.
    assert(!cadence.Observe(9, 8'334));  // An older frame fails the same check.
    assert(!cadence.Observe(11, 0));    // Clock overlap also leaves the window intact.
    assert(cadence.Observe(11, 16'667));

    const auto one = cadence.Statistics();
    assert(one && one->intervals == 1);
    assert(Close(one->framesPerSecond, 1'000'000.0 / 16'667));
    assert(one->p95IntervalUs == 16'667 && one->worstIntervalUs == 16'667);

    cadence.Reset();
    assert(!cadence.Statistics());
    assert(cadence.Observe(0, 10'000));
    std::uint64_t time = 10'000;
    for (std::uint64_t frame = 1; frame <= 120; ++frame) {
        time += frame == 1 ? 100'000 : 8'333;
        assert(cadence.Observe(frame, time));
    }
    const auto mixed = cadence.Statistics();
    assert(mixed && mixed->intervals == FrameCadence::kWindowIntervals);
    assert(mixed->p95IntervalUs == 8'333 && mixed->worstIntervalUs == 100'000);
    assert(cadence.Observe(121, time + 8'333));
    const auto full = cadence.Statistics();
    assert(full && full->intervals == FrameCadence::kWindowIntervals);
    assert(Close(full->framesPerSecond, 1'000'000.0 / 8'333));
    assert(full->p95IntervalUs == 8'333 && full->worstIntervalUs == 8'333);
}

static void TestAdaptiveTarget()
{
    AdaptiveFrameTarget pacing;
    assert(pacing.Target() == FrameTarget::Fps60);
    for (int frame = 0; frame < 120; ++frame)
        assert(pacing.Observe(false, 1'000) == FrameTarget::Fps60);
    for (int frame = 0; frame < 59; ++frame)
        assert(pacing.Observe(true, 7'500) == FrameTarget::Fps60);
    assert(pacing.Observe(true, 7'501) == FrameTarget::Fps60);
    for (int frame = 0; frame < 59; ++frame)
        assert(pacing.Observe(true, 7'500) == FrameTarget::Fps60);
    assert(pacing.Observe(true, 7'500) == FrameTarget::Fps120);
    assert(pacing.Observe(true, 8'334) == FrameTarget::Fps120);
    assert(pacing.Observe(true, 8'333) == FrameTarget::Fps120);
    assert(pacing.Observe(true, 12'000) == FrameTarget::Fps120);
    assert(pacing.Observe(true, 12'000) == FrameTarget::Fps120);
    assert(pacing.Observe(true, 12'000) == FrameTarget::Fps60);

    for (int frame = 0; frame < 60; ++frame)
        pacing.Observe(true, 5'000);
    assert(pacing.Target() == FrameTarget::Fps120);
    assert(pacing.Observe(false, 5'000) == FrameTarget::Fps60);
    for (int frame = 0; frame < 60; ++frame)
        pacing.Observe(true, 5'000);
    assert(pacing.Target() == FrameTarget::Fps120);
    assert(pacing.Observe(true, std::nullopt) == FrameTarget::Fps60);
    for (int frame = 0; frame < 59; ++frame)
        pacing.Observe(true, 5'000);
    pacing.Reset();
    assert(pacing.Observe(true, 5'000) == FrameTarget::Fps60);
}

static void TestQuickOverlay()
{
    FrameCadence cadence;
    std::uint64_t now=100, frame=1;
    assert(!ghquick::Measure(cadence,now).cadence);
    cadence.Observe(frame,now);
    for (int i=0;i<140;++i) cadence.Observe(++frame,now+=33333);
    auto normal=ghquick::Measure(cadence,now);
    assert(normal.cadence && !normal.uneven && normal.historyUs.front()==33333);
    for (int i=0;i<12;++i) cadence.Observe(++frame,now+=52000);
    auto uneven=ghquick::Measure(cadence,now);
    assert(uneven.uneven && uneven.historyUs[47]==33333 && uneven.historyUs[48]==52000);
    assert(!ghquick::Measure(cadence,now+2'000'000).cadence);
    assert(!ghquick::Measure(cadence,now-1).cadence);
    cadence.Reset();
    cadence.Observe(++frame,now+=10000);
    cadence.Observe(++frame,now+=8333);
    auto warm=ghquick::Measure(cadence,now);
    assert(warm.cadence && !warm.uneven && warm.historyUs[58]==0 && warm.historyUs[59]==8333);
}

int main()
{
    TestSplit();
    TestCadence();
    TestQuickOverlay();
    TestAdaptiveTarget();
    std::puts("Presentation layout, cadence, and adaptive target tests passed.");
}
