#include "gh_store_browse_nav.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <queue>
#include <set>
#include <tuple>

using ghstorebrowse::Direction;
using ghstorebrowse::Focus;

static void CheckReachability(int count)
{
    constexpr std::array moves{Direction::Left, Direction::Right, Direction::Up, Direction::Down};
    std::queue<Focus> pending;
    std::set<std::tuple<int, int, bool>> visited;
    std::set<int> reachableCards, railCategories;
    pending.emplace();

    while (!pending.empty()) {
        const auto focus = pending.front();
        pending.pop();
        assert(focus.category >= 0 && focus.category < ghstorebrowse::Categories);
        if (!visited.emplace(focus.category, focus.selected, focus.rail).second) continue;
        if (focus.rail) {
            railCategories.insert(focus.category);
        } else {
            assert(focus.selected >= 0 && focus.selected < count);
            if (focus.category == 1) reachableCards.insert(focus.selected);
        }
        for (auto move : moves) {
            auto next = focus;
            next.Move(move, count);
            pending.push(next);
        }
    }
    assert(railCategories.size() == ghstorebrowse::Categories);
    assert(reachableCards.size() == static_cast<size_t>(count));
}

int main()
{
    // Every partial last page of the five-card mosaic must be reachable using
    // the controller alone, including scrolling back across page boundaries.
    for (int count = 0; count <= 64; ++count) CheckReachability(count);

    Focus focus;
    focus.Move(Direction::Right, 9);
    assert(!focus.rail && focus.selected == 0);
    focus.Move(Direction::Down, 9);
    assert(focus.selected == 3);
    focus.Move(Direction::Down, 9);
    assert(focus.selected == 5);
    focus.Move(Direction::Up, 9);
    assert(focus.selected == 3);
    focus.Move(Direction::Left, 9);
    assert(focus.rail);
    focus.Move(Direction::Right, 9);
    assert(!focus.rail && focus.selected == 3);
    focus.Move(Direction::Left, 9);
    focus.Move(Direction::Up, 9);
    assert(focus.rail && focus.category == 0 && focus.selected == 0);
    // A returning response may replace a longer list with a shorter or empty one.
    focus.rail = false;
    focus.selected = 8;
    focus.Clamp(2);
    assert(focus.selected >= 0 && focus.selected < 2);
    focus.Clamp(0);
    assert(focus.rail);
    std::puts("Steam store category, controller focus and partial-page navigation passed");
}
