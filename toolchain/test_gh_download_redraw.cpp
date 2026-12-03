#include "gh_download_redraw.h"
#include "gh_download_progress.h"
#include <limits>

#include <cassert>

using ghdownload::ProgressDisplay;
using ghdownload::Result;

static void checkDisplayedProgress()
{
    ProgressDisplay display;
    auto show = [&](uint64_t t, int percent, int files) {
        return display.Draw(Result::Running, false, percent, files, 1000, t, true);
    };
    // New view opens at the observed values. Subsequent steps leave room
    // between integer percentages; counters never lead the verified writer.
    assert(show(100, 12, 100).files == 100);
    assert(show(110, 24, 700).percent == 12);
    const auto half = show(185, 24, 700);
    assert(half.percent == 18 && half.files == 400);
    const auto retarget = show(185, 76, 900);
    assert(retarget.percent == half.percent && retarget.files == half.files);
    double previous = retarget.percent;
    for (unsigned t = 186; t <= 335; ++t) {
        const auto frame = show(t, 76, 900);
        assert(frame.percent > previous && frame.percent <= 76);
        assert(frame.files >= 400 && frame.files <= 900);
        previous = frame.percent;
    }
    assert(show(335, 76, 900).files == 900);
    assert(show(2800, 76, 900).percent == 76); // stalled, no extrapolation
    assert(show(2810, 3, 4).percent == 3 && show(2810, 3, 4).files == 4);
    assert(display.Draw(Result::Running, false, 9, 3, 400, 2820, true).files == 3);

    // A burst of a thousand tiny files never forces a frame or advances
    // completion ahead of the source. After a quiet window the display settles.
    ProgressDisplay burst;
    for (int i=0; i<=1000; ++i) {
        const auto frame = burst.Draw(Result::Running, false, i/10, i, 1000, i, true);
        assert(frame.percent <= i/10 && frame.percent <= 99 && frame.files <= i);
    }
    const auto last = burst.Draw(Result::Running, false, 100, 1000, 1000, 1150, true);
    assert(last.percent == 99 && last.files == 1000);
    assert(burst.Draw(Result::Installed, false, 100, 1000, 1000, 1151, true).percent == 100);

    // Cancellation, errors, lower totals, a hidden page and clock rollback
    // each snap to the newest authoritative sample.
    ProgressDisplay interrupted;
    auto f = interrupted.Draw(Result::Queued, false, 80, 700, 1000, 5000, true);
    assert(f.percent == 0 && f.files == 0 && f.total == 0);
    interrupted.Draw(Result::Running, false, 60, 800, 1000, 5010, true);
    f = interrupted.Draw(Result::Running, true, 61, 810, 1000, 5011, true);
    assert(f.stopping && f.percent == 61 && f.files == 810);
    f = interrupted.Draw(Result::Stopped, true, 60, 790, 1000, 5012, true);
    assert(!f.stopping && f.percent == 60 && f.files == 790);
    f = interrupted.Draw(Result::Failed, false, 100, 88, 50, 5013, true);
    assert(f.percent == 99 && f.files == 50);
    f = interrupted.Draw(Result::Running, false, 48, 36, 140, 10000, true);
    assert(f.percent == 48 && f.files == 36);
    f = interrupted.Draw(Result::Running, false, 50, 40, 140, 100, true);
    assert(f.percent == 50 && f.files == 40);
    f = interrupted.Draw(Result::Running, false, -1, -2, -4, 101, true);
    assert(f.percent == 0 && f.files == 0 && f.total == 0);
    f = interrupted.Draw(Result::Running, false, 85, 42, 90, 102, false);
    assert(f.percent == 85 && f.files == 42); // reduced motion
    ProgressDisplay retry;
    f = retry.Draw(Result::Running, false, 0, 0, 90, 103, true);
    assert(f.percent == 0 && f.files == 0);

    // Multiple visible surfaces sample the same job at the same timestamp;
    // neither read modifies the writer's counters or delays the next job.
    struct Snapshot { int percent = 0, completed = 0; ProgressDisplay display; };
    ghdownload::Job<Snapshot> first(10, true, {}), next(10, true, {});
    auto paint = [](auto& job, uint64_t time) {
        return job.Present([&](Result state, auto& sample) {
            return sample.display.Draw(state, job.stop.load(), sample.percent, sample.completed, 600, time, true);
        });
    };
    first.Begin();
    paint(first, 0);
    first.Update([](auto& p) { p.percent = 10; p.completed = 425; });
    paint(first, 10);
    const auto wall = paint(first, 85);
    const auto detail = paint(first, 85);
    assert(wall.percent == 5 && detail.percent == wall.percent && detail.files == wall.files);
    assert(first.Read().second.completed == 425);
    first.Finish(false);
    assert(paint(first, 86).files == 425);
    next.Begin();
    assert(paint(next, 87).percent == 0); // same app ID, new acquisition
    next.Finish(true);
    assert(paint(next, 88).percent == 100);

    constexpr int maxFiles = std::numeric_limits<int>::max();
    retry.Draw(Result::Running, false, 2, 0, maxFiles, 104, true);
    retry.Draw(Result::Running, false, 90, maxFiles, maxFiles, 105, true);
    f = retry.Draw(Result::Running, false, 90, maxFiles, maxFiles, 180, true);
    assert(f.files == maxFiles / 2);
}
int main()
{
    checkDisplayedProgress();
    GhDownloadRedraw redraw;
    assert(redraw.Due(0, false));
    for (unsigned tick = 1; tick < 200; ++tick) assert(!redraw.Due(tick, false));
    assert(redraw.Due(200, false));
    assert(!redraw.Due(200, false));
    assert(redraw.Due(201, true));  // A phase change, terminal update or cancellation.
    assert(redraw.Due(201, true));  // Distinct transitions can occur on the same tick.
    assert(!redraw.Due(400, false));
    assert(redraw.Due(401, false));

    GhDownloadRedraw nextAcquisition;
    assert(nextAcquisition.Due(402, false));
}
