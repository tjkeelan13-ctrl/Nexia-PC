#include "../src/loader/gh_game_volume.h"
#include <atomic>
#include <cassert>
#include <thread>

struct Master {
    bool reject = false;
    float gain = 1.0f;
    int SetVolume(float value) {
        if (reject) return -1;
        gain = value;
        return 0;
    }
};

int main() {
    ghds::GameVolume<Master> control;
    Master guest, dashboard;
    assert(control.Percent() == 100);
    assert(control.Set(25));
    control.Attach(guest);
    assert(guest.gain == .25f && dashboard.gain == 1.0f);
    assert(control.Set(-1) && guest.gain == 0.0f && control.Percent() == 0);
    guest.reject = true;
    assert(!control.Set(75) && control.Percent() == 0 && guest.gain == 0.0f);
    guest.reject = false;
    assert(control.Set(101) && guest.gain == 1.0f && control.Percent() == 100);

    // The audio engine's initialization can race a controller adjustment.
    // Whichever gets the lock first, the final gain must match the UI.
    for (int i = 0; i < 128; ++i) {
        ghds::GameVolume<Master> race;
        Master late;
        std::atomic<bool> start{};
        std::thread audio([&] {
            while (!start.load()) std::this_thread::yield();
            race.Attach(late);
        });
        start.store(true);
        assert(race.Set(50));
        audio.join();
        assert(late.gain == .5f && race.Percent() == 50);
    }

    ghds::GameVolume<Master> pending;
    Master unavailable;
    unavailable.reject = true;
    assert(pending.Set(25));
    pending.Attach(unavailable);
    assert(pending.Percent() == 100 && unavailable.gain == 1.0f);
}
