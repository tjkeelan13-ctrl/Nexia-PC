#include "gh_guide_downloads.h"
#include <cassert>
#include <cstdio>

int main()
{
    using ghguidedl::Eligible;
    assert(Eligible(2, 1, true, true, false, true, false));
    assert(Eligible(2, 1, true, false, true, true, false));
    assert(!Eligible(1, 1, true, true, false, true, false));
    assert(!Eligible(0, 1, true, true, false, true, false));
    assert(!Eligible(2, 1, false, true, false, true, false));
    assert(!Eligible(2, 1, true, false, false, true, false));
    assert(!Eligible(2, 1, true, true, false, false, false));
    assert(!Eligible(2, 1, true, true, false, true, true));

    ghguidedl::Cursor c;
    c.Move(-1, 0);
    assert(c.selected == 0 && c.first == 0);
    for (int i = 0; i < 10; ++i) c.Move(1, 9);
    assert(c.selected == 8 && c.first == 5);
    assert(!c.Removing(3));
    c.Move(0, 8);
    assert(c.selected == 7 && c.first == 4);
    assert(c.Removing(7));
    c.Move(0, 7);
    assert(c.selected == 6 && c.first == 3);
    c.Move(-6, 7);
    assert(c.selected == 0 && c.first == 0);
    c.Move(995, 100000);
    assert(c.selected == 995 && c.first == 992);
    std::puts("In-game download eligibility, four-row scrolling and completion selection passed");
}
