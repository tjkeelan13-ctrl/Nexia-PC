#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace ghpresentation {

struct Extent {
    std::uint32_t width;
    std::uint32_t height;
};

struct Tile {
    std::uint32_t x;
    std::uint32_t y;
    Extent size;
};

struct Viewport {
    double x;
    double y;
    double width;
    double height;
};

enum class Split {
    VerticalDivider,
    HorizontalDivider,
};

struct PlayerView {
    Tile tile;
    Viewport content;
};

using TwoPlayerLayout = std::array<PlayerView, 2>;

// Fit both players to the same projection aspect. The compositor clears the
// target first, then draws into content and clips each draw to its own tile.
inline std::optional<TwoPlayerLayout> SplitTwoPlayers(
    Extent output, Extent projection, Split split = Split::VerticalDivider)
{
    if (output.width == 0 || output.height == 0 ||
        projection.width == 0 || projection.height == 0)
        return std::nullopt;

    Tile first{0, 0, output};
    Tile second{0, 0, output};
    if (split == Split::VerticalDivider) {
        first.size.width = second.size.width = output.width / 2;
        second.x = output.width - second.size.width;
    } else {
        first.size.height = second.size.height = output.height / 2;
        second.y = output.height - second.size.height;
    }
    // An odd split dimension leaves one pixel between two equal-sized tiles.
    if (first.size.width == 0 || first.size.height == 0)
        return std::nullopt;

    const auto fit = [projection](Tile tile) {
        const auto [width, height] = tile.size;
        const bool widthLimited = std::uint64_t{width} * projection.height <=
                                  std::uint64_t{height} * projection.width;
        const double fittedWidth = widthLimited ? width :
            static_cast<double>(height) * projection.width / projection.height;
        const double fittedHeight = widthLimited ?
            static_cast<double>(width) * projection.height / projection.width : height;
        return PlayerView{
            tile,
            {tile.x + (width - fittedWidth) / 2, tile.y + (height - fittedHeight) / 2,
             fittedWidth, fittedHeight}
        };
    };
    return TwoPlayerLayout{fit(first), fit(second)};
}

struct FrameStatistics {
    std::size_t intervals;
    double framesPerSecond;
    std::uint64_t p95IntervalUs;
    std::uint64_t worstIntervalUs;
    std::uint64_t medianIntervalUs;
};

class FrameCadence {
public:
    static constexpr std::size_t kWindowIntervals = 120;

    // Observe only successful presentations of guest content. Reusing the
    // last ID for a repeated frame prevents refreshes inflating gameplay FPS.
    bool Observe(std::uint64_t frameId, std::uint64_t monotonicUs)
    {
        if (hasFrame_) {
            if (frameId <= lastFrame_ || monotonicUs <= lastUs_)
                return false;
            intervals_[next_] = monotonicUs - lastUs_;
            next_ = (next_ + 1) % kWindowIntervals;
            count_ = (std::min)(count_ + 1, kWindowIntervals);
        }
        hasFrame_ = true;
        lastFrame_ = frameId;
        lastUs_ = monotonicUs;
        return true;
    }

    std::optional<FrameStatistics> Statistics() const
    {
        if (count_ == 0)
            return std::nullopt;

        auto sorted = intervals_;
        auto end = sorted.begin() + static_cast<std::ptrdiff_t>(count_);
        std::sort(sorted.begin(), end);
        double elapsedUs = 0;
        for (auto interval = sorted.begin(); interval != end; ++interval)
            elapsedUs += static_cast<double>(*interval);
        const std::size_t rank95 = (count_ * 95 + 99) / 100;
        return FrameStatistics{
            count_, static_cast<double>(count_) * 1'000'000 / elapsedUs,
            sorted[rank95 - 1], sorted[count_ - 1], sorted[(count_-1)/2]
        };
    }

    std::uint64_t RecentInterval(std::size_t age) const
    {
        return age < count_ ? intervals_[(next_ + kWindowIntervals - 1 - age) % kWindowIntervals] : 0;
    }
    std::uint64_t LastUs() const { return lastUs_; }

    void Reset() { *this = {}; }

private:
    std::array<std::uint64_t, kWindowIntervals> intervals_{};
    std::size_t next_ = 0;
    std::size_t count_ = 0;
    std::uint64_t lastFrame_ = 0;
    std::uint64_t lastUs_ = 0;
    bool hasFrame_ = false;
};

enum class FrameTarget {
    Fps60 = 60,
    Fps120 = 120,
};

class AdaptiveFrameTarget {
public:
    // Work time covers the critical path for a fresh frame, including both
    // players when present. It excludes pacing waits so 60 FPS is not sticky.
    // Missing or delayed measurements fail back to the conservative target.
    FrameTarget Observe(bool displaySupports120, std::optional<std::uint64_t> workUs)
    {
        if (!displaySupports120 || !workUs || *workUs == 0) {
            *this = {};
        } else if (target_ == FrameTarget::Fps60) {
            goodFrames_ = *workUs <= kHeadroomUs ? goodFrames_ + 1 : 0;
            if (goodFrames_ >= kPromotionFrames) {
                target_ = FrameTarget::Fps120;
                goodFrames_ = 0;
            }
        } else {
            slowFrames_ = *workUs > k120BudgetUs ? slowFrames_ + 1 : 0;
            if (slowFrames_ >= kDemotionFrames)
                *this = {};
        }
        return target_;
    }

    FrameTarget Target() const { return target_; }
    void Reset() { *this = {}; }

private:
    static constexpr std::uint64_t k120BudgetUs = 1'000'000 / 120;
    static constexpr std::uint64_t kHeadroomUs = 7'500;
    static constexpr unsigned kPromotionFrames = 60;
    static constexpr unsigned kDemotionFrames = 3;
    FrameTarget target_ = FrameTarget::Fps60;
    unsigned goodFrames_ = 0;
    unsigned slowFrames_ = 0;
};

}  // namespace ghpresentation
