#include "gh_guide_downloads.h"
#include "gh_guide_menu.h"
#include <cassert>
#include <cstdio>

int main()
{
    using ghguide::Item;
    for (bool friends : {false, true}) {
        for (bool downloads : {false, true}) {
            ghguide::Menu rows(friends, downloads, false);
            int i = 0;
            assert(rows.rows[i++] == Item::GameControls);
            assert(rows.rows[i++] == Item::Input);
            if (friends) assert(rows.rows[i++] == Item::Friends);
            if (downloads) assert(rows.rows[i++] == Item::Downloads);
            assert(rows.rows[i++] == Item::Quit);
            assert(i == rows.count);
            assert(rows.Top(rows.count - 1) + rows.Height() < 476); // footer starts at 476
        }
    }
    const ghguide::Menu quick(true,true,true);
    assert(quick.count == 6 && quick.rows[1] == Item::Quick && quick.rows[5] == Item::Quit);
    assert(quick.Top(0) >= 140 && quick.Top(5) + quick.Height() < 476);
    using ghguide::ControlAction;
    for (int row = 0; row <= ghguide::RemapRow; ++row) {
        assert(ghguide::ChooseControl(row, false, false, true) == ControlAction::None);
        assert(ghguide::ChooseControl(row, true, false, false) == ControlAction::None);
        assert(ghguide::ChooseControl(row, true, true, true) == ControlAction::Back);
        assert(ghguide::ChooseControl(row, false, true, false) == ControlAction::Back);
        assert(ghguide::ChooseControl(row, true, false, true) ==
               (row == ghguide::RemapRow ? ControlAction::ToggleRemap : ControlAction::ApplyMode));
    }

    // Focus may move without changing the active mode; only its row is marked active.
    for (int active = 0; active < ghguide::RemapRow; ++active) {
        int row = active;
        for (int step = 0; step < 6; ++step) row = ghguide::MoveControlRow(row, true, false);
        assert(row == 0);
        for (int i = 0; i < ghguide::RemapRow; ++i) {
            assert(row == i);
            assert(ghguide::ControlArt(row, active, false) == (i == active ? i + 3 : i));
            row = ghguide::MoveControlRow(row, false, true);
        }
        assert(ghguide::MoveControlRow(row, false, true) == ghguide::RemapRow);
        assert(ghguide::ControlArt(row, active, false) == 6);
        assert(ghguide::ControlArt(row, active, true) == 7);
        assert(ghguide::MoveControlRow(row, false, false) == row);
    }

    for (int tab = 0; tab < 3; ++tab) {
        const int previous = ghguide::StepInputTab(tab, -1);
        const int next = ghguide::StepInputTab(tab, 1);
        assert(previous >= 0 && next < 3 && previous != next);
        assert(ghguide::StepInputTab(previous, 1) == tab);
        assert(ghguide::StepInputTab(next, -1) == tab);
    }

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
    std::puts("Guide navigation, input tabs and download selection passed");
}
