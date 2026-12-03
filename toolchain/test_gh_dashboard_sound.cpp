#include "../src/loader/gh_dashboard_sound.h"
#include "../src/loader/gh_settings_menu.h"
#include <cassert>
#include <iostream>
#include <set>

int main()
{
    using namespace ghdashsound;
    std::set<unsigned> lengths;
    for (Cue cue : {Cue::Focus, Cue::Select, Cue::Back, Cue::Tab}) {
        const auto clip = Render(cue);
        assert(clip.count <= clip.samples.size());
        assert(!clip.samples.front() && !clip.samples[clip.count - 1]);
        int peak = 0;
        for (unsigned i = 0; i < clip.count; ++i)
            peak = (std::max)(peak, std::abs(int(clip.samples[i])));
        assert(peak > 1500 && peak < 7000 && lengths.insert(clip.count).second);
    }
    PlaybackDeadlines playback;
    unsigned checks = 0;
    auto focusQueued = [&](unsigned i) { ++checks; return i == static_cast<unsigned>(Cue::Focus); };
    playback.Submitted(Cue::Focus, 100);
    playback.Submitted(Cue::Tab, 500);
    assert(!playback.Stalled(1099, focusQueued) && checks == 0);
    assert(playback.Stalled(1100, focusQueued)); // A new Tab must notice the old Focus buffer.
    assert(!playback.Stalled(1501, [](unsigned) { return false; }));
    checks = 0;
    assert(!playback.Stalled(5000, focusQueued) && checks == 0); // Drained voices incur no polling.
    Mailbox queue;
    Cue cue;
    assert(!queue.Take(cue));
    queue.Post(Cue::Focus);
    queue.Post(Cue::Select);
    queue.Post(Cue::Focus);
    assert(queue.Take(cue) && cue == Cue::Select && !queue.Take(cue));
    queue.Post(Cue::Focus);
    queue.Post(Cue::Tab);
    queue.Post(Cue::Back);
    assert(queue.Take(cue) && cue == Cue::Back && !queue.Take(cue));
    ghsettings::Menu settings(true, true, ghsettings::Tab::Controls, true);
    settings.Input(ghinput::Down,0,0);
    assert(settings.Input(ghinput::Open,0,0) == ghsettings::Action::Sounds);
    ghsettings::Menu baseline(false, false, ghsettings::Tab::Controls);
    assert(baseline.Count() == 1);
    std::cout << "Dashboard sound synthesis, coalescing and controller mute access passed.\n";
}
