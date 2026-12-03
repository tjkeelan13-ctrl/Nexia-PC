// Host regression for controller and pointer transitions. No graphics device required.
#include "../src/loader/gh_ui_motion.h"
#include <cassert>
#include <cmath>
#include <cstdio>

int main()
{
    using namespace ghuimotion;
    Items items;
    auto sample = [&](uint64_t t, bool active) {
        items.Begin(t, L"Library");
        return items.Sample(Part::Cover, 81, active);
    };
    assert(sample(100, true) == 0.f);
    assert(sample(118, true) > 0.f);
    float mid = sample(150, true);
    assert(mid > .5f && mid < 1.f);
    assert(sample(150, false) == mid);  // losing focus mid-flight does not jump
    float lower = sample(174, false);
    assert(lower > 0.f && lower < mid);
    assert(sample(174, true) == lower);
    assert(sample(324, true) == 1.f);
    assert(sample(420, true) == 1.f);
    assert(sample(420, false) == 1.f);
    assert(sample(700, false) == 0.f);
    // Rapid traversal of a large virtual list stays bounded. Visible cells sharing
    // a position still have independent transitions when their item IDs change.
    for (unsigned i = 0; i != 4000; ++i) {
        items.Begin(701+i, L"Library");
        assert(items.Sample(Part::Cover, i, true) == 0.f);
        assert(items.Sample(Part::Cover, i+1, false) == 0.f);
    }
    items.Begin(5000, L"Packages");
    assert(items.Sample(Part::Cover, 3999, true) == 0.f);
    items.Begin(5100, L"Packages");
    items.Begin(5200, L"Packages");
    assert(items.Sample(Part::Cover, 3999, true) == 0.f); // hidden then reused
    assert(Contains(12.f, 16.f, 12.f, 16.f, 40.f, 65.f));
    assert(!Contains(40.f, 16.f, 12.f, 16.f, 40.f, 65.f));
    assert(!Contains(12.f, 65.f, 12.f, 16.f, 40.f, 65.f));
    Guide guide;
    auto start = guide.Reveal(3, 6, 1000);
    assert(start > 0.f && start < .25f);
    assert(guide.Reveal(3, 6, 1075) > .8f);
    assert(guide.Reveal(3, 6, 2000) == 1.f);
    assert(guide.Reveal(3, 7, 2001) == start);
    assert(guide.Reveal(1, 7, 2050) == start);
    puts("UI motion timing, reversal, identity, pointer bounds and guide reveal passed");
}
