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
    assert(FocusGrowth(1000,40,1.f,1.f) <= .0061f);
    assert(FocusGrowth(60,60,1.f,1.f) > .04f);
    assert(FocusGrowth(60,60,1.f,0.f) == 0.f);
    HubSlide slide;
    assert(slide.Offset(0,0,100,true) == 0.f);
    assert(slide.Offset(1,1,140,true) == 1.f);
    const auto remaining = slide.Offset(1,1,180,true);
    assert(remaining > 0.f && remaining < 1.f);
    assert(std::abs(slide.Offset(2,0,180,true)-(remaining-1.f)) < .0001f);
    assert(slide.Offset(2,0,340,true) == 0.f);
    assert(slide.Offset(3,1,341,false) == 0.f);
    assert(slide.Offset(3,1,342,true) == 0.f);
    // Start Home from the left, then go back to System while Home is travelling.
    assert(slide.Offset(4,0,400,true) == -1.f);
    const auto homeOffset = slide.Offset(4,0,435,true);
    assert(homeOffset > -1.f && homeOffset < 0.f);
    assert(slide.Offset(6,0,435,true) == homeOffset); // two switches before this paint
    assert(std::abs(slide.Offset(7,1,435,true)-(homeOffset+1.f)) < .0001f);
    assert(slide.Offset(7,1,465,false)==0.f);
    MenuEntrance menu;
    assert(menu.Progress(MenuPage::Settings, 0, 100, true) == 0.f);
    const float entering = menu.Progress(MenuPage::Settings, 0, 140, true);
    assert(entering > 0.f && entering < 1.f);
    assert(MenuShade(entering, 0.f) < MenuShade(entering, 1.f));
    assert(MenuShade(0.f, 1.f) < .5f && MenuShade(1.f, 1.f) == 0.f);
    // Repeated paints (including focus, dropdown, settings save, or a library
    // rescan) keep the same route. Only a new tab or opened menu restarts.
    assert(menu.Progress(MenuPage::Settings, 0, 250, true) == 1.f);
    assert(menu.Progress(MenuPage::Settings, 0, 800, true) == 1.f);
    assert(menu.Progress(MenuPage::Settings, 1, 801, true) == 0.f);
    assert(menu.Progress(MenuPage::Settings, 0, 840, true) == 0.f);
    uint64_t clock = 900;
    for (MenuPage page : {MenuPage::Library, MenuPage::Game, MenuPage::Reports,
                          MenuPage::Sharing, MenuPage::Updates, MenuPage::Manage}) {
        assert(menu.Progress(page, 0, clock, true) == 0.f);
        clock += durationMs;
        assert(menu.Progress(page, 0, clock, true) == 1.f);
    }
    // Switching off immediately settles any moving page. Re-enabling while
    // still on it cannot make a settled UI pulse.
    assert(menu.Progress(MenuPage::Game, 220, ++clock, true) == 0.f);
    assert(menu.Progress(MenuPage::Game, 220, ++clock, false) == 1.f);
    assert(menu.Progress(MenuPage::Game, 220, ++clock, true) == 1.f);
    assert(menu.Progress(MenuPage::Game, 4000, ++clock, false) == 1.f);
    assert(menu.Progress(MenuPage::Game, 4000, ++clock, true) == 1.f);
    Guide guide;
    auto start = guide.Reveal(3, 6, 1000);
    assert(start > 0.f && start < .25f);
    assert(guide.Reveal(3, 6, 1075) > .8f);
    assert(guide.Reveal(3, 6, 2000) == 1.f);
    assert(guide.Reveal(3, 7, 2001) == start);
    assert(guide.Reveal(1, 7, 2050) == start);
    puts("UI motion timing, child-menu entry, reversal, pointer bounds and guide reveal passed");
}
