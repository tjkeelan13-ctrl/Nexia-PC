#include "../src/loader/gh_ui_nexia_metrics.h"

#include <cassert>
#include <cmath>

int main()
{
    using ghnexiaui::Wall;
    const auto hd = Wall(1480.f, 764.f, 1.f, 0, 20);
    const auto compact = Wall(868.f, 400.f, 1.f, 0, 20);
    assert(hd.columns == 5 && hd.rows >= 2);
    assert(std::fabs(hd.stepX - hd.coverW - hd.gap) < 0.001f);
    assert(compact.columns == 5 && compact.rows == 1 && compact.coverW >= 132.f);
    assert(Wall(868.f, 400.f, 1.4f, 0, 20).columns < compact.columns);
    assert(Wall(32.f, 64.f, 1.f, 3, 1).columns == 1);
    assert(Wall(0.f, 64.f, 1.f, 5, 20).coverH == 0.f);
    assert(Wall(868.f, 60.f, 1.f, 100, 20).rows == 1);

    constexpr float widths[] = {420.f, 868.f, 1040.f, 1480.f, 1760.f};
    constexpr float heights[] = {96.f, 320.f, 400.f, 600.f, 764.f};
    constexpr float scales[] = {0.8f, 1.f, 1.4f};
    for (float width : widths) {
        for (float height : heights) {
            for (float scale : scales) {
                const auto wall = Wall(width, height, scale, 0, 171);
                assert(wall.columns >= 1 && wall.rows >= 1);
                assert(wall.coverW > 0.f && wall.coverH > 0.f);
                assert(std::fabs(wall.coverW * 1.5f - wall.coverH) < 0.001f);
                assert(wall.coverW + wall.stepX * (wall.columns - 1) <= width + 0.001f);
                assert(wall.coverH * wall.rows + wall.gap * (wall.rows - 1) <= height + 0.001f);
            }
        }
    }
}
