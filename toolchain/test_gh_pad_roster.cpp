#include "gh_pad_roster.h"
#include "gh_pad_poll.h"
#include "gh_wgi_menu_capture.h"

#include <cassert>
#include <cstdio>
#include <limits>
#include <vector>

using namespace ghinput;

// Values from Windows.Gaming.Input. The Windows build instantiates the same
// filter with the platform's actual named enum types.
enum class Required { Menu=1, View=2, Accept=4, Cancel=8, Up=16, Down=32, Left=64, Right=128 };
enum class Optional { Context1=1, Context2=2, Context3=4, Context4=8, PageUp=16, PageDown=32,
                      PageLeft=64, PageRight=128, ScrollUp=256, ScrollDown=512, ScrollLeft=1024, ScrollRight=2048 };

static void TestNavigationCapture()
{
    auto check = [](uint32_t capture, uint32_t requiredMask, uint32_t optionalMask) {
        // Unknown future buttons survive and absent buttons are never synthesized.
        for (uint32_t pattern : {0xffffffffu, 0u, 0xaaaaaaaau, 0x55555555u}) {
            uint32_t required = pattern, optional = pattern;
            FilterNavigationReading<Required,Optional>(capture, required, optional);
            assert(required == (pattern & ~requiredMask));
            assert(optional == (pattern & ~optionalMask));
        }
    };
    check(0, 0, 0);
    check(ghguestmenu::MenuInputs, 0xfc, 0xfc0);
    check(B | RB | DpadLeft, 0x48, 0x80);
    check(ghguestmenu::LeftStick, 0xf0, 0);
    check(ghguestmenu::RightStick, 0, 0xf00);
    check(ghguestmenu::LeftTrigger | ghguestmenu::RightTrigger, 0, 0x30);
    check(X | Y | uint16_t(NavXi::L3) | uint16_t(NavXi::R3), 0, 0xf);
    check(uint16_t(NavXi::Menu) | uint16_t(NavXi::View), 3, 0);
}

int main()
{
    PadSampleClock clock;
    assert(!clock.Expire(10000));
    for (uint64_t t=0; t<3600000; t+=16) {
        clock.Published(t);  // one hour with no change to any stick or button
        assert(!clock.Expire(t+16));
    }
    clock.Published(3600000);
    assert(!clock.Expire(3601999));
    assert(clock.Expire(3602000));
    assert(!clock.Expire(3695000)); // still blocked, release only once
    clock.Published(3695016);
    assert(!clock.Expire(3695032));
    assert(clock.Expire(3697016));
    TestNavigationCapture();
    PadPollBackoff retry;
    uint64_t now = std::numeric_limits<uint64_t>::max() - 100;
    assert(retry.Ready(now));
    assert(retry.RecordFailure(now));
    for (const uint64_t delay : {250, 500, 1000, 2000, 4000, 4000}) {
        assert(!retry.Ready(now + delay - 1));
        now += delay;
        assert(retry.Ready(now));
        assert(!retry.RecordFailure(now));
    }

    retry.Reset();
    assert(retry.Ready(now) && retry.RecordFailure(now));
    assert(retry.Ready(now + 250));

    // Use object instances (not device IDs) and retire the old one at unplug.
    // Polling an invalid item can throw even after enumeration succeeded.
    struct Source { int key; PadValues state; bool usable; };
    Source original{1, {.buttons=0x1000,.leftTrigger=1}, true};
    Source replacement{1, {.buttons=0x2000,.rightX=.75f}, true};
    Source other{2, {.buttons=0x4000}, true};
    std::vector<Source*> live{&original};
    bool brokerDown = false;
    unsigned reads = 0;
    PadValues sample{};
    const auto poll = [&] {
        return PollCurrentPad(sample, [&] {
            if (brokerDown) throw 1;
            return live.size();
        }, [&](unsigned index) {
            ++reads;
            if (!live[index]->usable) throw 2;
            return live[index]->state;
        });
    };
    assert(poll() == PadPollResult::Connected && sample.buttons == 0x1000);
    original.usable = false;
    assert(poll() == PadPollResult::Unavailable && !sample.buttons && !sample.leftTrigger);
    live.clear();
    assert(poll() == PadPollResult::Empty && !sample.buttons);
    live = {&replacement};
    brokerDown = true;
    assert(poll() == PadPollResult::Unavailable && !sample.rightX);
    brokerDown = false;
    assert(original.key == replacement.key && poll() == PadPollResult::Connected);
    assert(sample.buttons == 0x2000 && sample.rightX == .75f && !sample.leftTrigger);
    live = {&original, &other};
    assert(poll() == PadPollResult::Connected && sample.buttons == 0x4000 && !sample.rightX);
    assert(reads == 5);

    constexpr ProviderKey padOne = 15, padTwo = 42, extra = 777;
    constexpr auto one = PlayerId::One, two = PlayerId::Two;
    constexpr uint16_t menu = 0x0010, left = 0x0004, right = 0x0008;
    const PadObservation first{padOne, {.buttons = 0x1000, .leftTrigger = 2, .leftX = -2}};
    const PadObservation second{padTwo, {.buttons = 0x2000, .rightX = 0.5f}};
    const PadObservation third{extra, {.buttons = 0x4000}};
    PadRoster roster;
    assert(roster.DeviceFor(one) == 0 && roster.DeviceFor(two) == 0);
    assert(!roster.ReadSnapshot(0).connected && !roster.ReadSnapshot(1).id);
    assert(!roster.UnassignDevice(0));
    assert(!roster.AssignDevice(1, two));

    const std::array observations{first, first, second};
    roster.Update(observations, 10);
    const auto idOne = roster.DeviceFor(one), idTwo = roster.DeviceFor(two);
    assert(idOne && idTwo && idOne != idTwo);
    assert((roster.EnumerateDevices() == std::array<DeviceId, 4>{idOne, idTwo, 0, 0}));
    assert(roster.PlayerSnapshot(one).generation == 1);
    assert(roster.PlayerSnapshot(one).sequence == 1);
    assert(roster.PlayerSnapshot(one).sampleTimeMs == 10);
    assert(roster.PlayerSnapshot(one).values.leftTrigger == 1);
    assert(roster.PlayerSnapshot(one).values.leftX == -1);
    assert(roster.PlayerSnapshot(two).values.rightX == 0.5f);

    roster.Update(std::array{second, first, third}, 20);
    assert(roster.DeviceFor(one) == idOne && roster.DeviceFor(two) == idTwo);
    assert(roster.PlayerSnapshot(one).sequence == 2);
    assert(roster.PlayerSnapshot(two).values.buttons == 0x2000);
    assert(roster.EnumerateDevices()[2] != 0);
    assert(!roster.AssignDevice(idOne, static_cast<PlayerId>(2)));

    roster.Update(std::array{third, second}, 30);
    const auto disconnected = roster.PlayerSnapshot(one);
    assert(disconnected.id == idOne && !disconnected.connected && disconnected.generation == 2);
    assert(disconnected.values.buttons == 0 && disconnected.values.leftTrigger == 0);
    assert(disconnected.values.leftX == 0 && disconnected.values.leftY == 0);
    assert(roster.PlayerSnapshot(two).connected && roster.PlayerSnapshot(two).generation == 1);
    assert(!roster.AssignDevice(idOne, two));
    roster.Update(std::array{second, first}, 40);
    assert(roster.DeviceFor(one) == idOne && roster.PlayerSnapshot(one).generation == 3);
    assert(roster.PlayerSnapshot(one).values.buttons == 0x1000);
    assert(roster.PlayerSnapshot(two).generation == 1);
    assert(!disconnected.connected);  // Prior snapshots don't change after publication.

    // Menu chords held on entry, disconnect, or outside the hub are inert.
    const PadObservation claimTwo{padOne, {.buttons = menu | right}};
    roster.Update(std::array{claimTwo, second}, 50);
    roster.Update(std::array{claimTwo, second}, 60, true);
    roster.Update(std::array{claimTwo, second}, 70, true);
    assert(roster.DeviceFor(one) == idOne && !roster.LastAssignment().revision);
    roster.Update(std::array{first, second}, 80, true);
    roster.Update(std::array{claimTwo, second}, 90, true);
    assert(roster.DeviceFor(two) == idOne && roster.DeviceFor(one) == idTwo);
    const auto claim = roster.LastAssignment();
    assert(claim.device == idOne && claim.player == two && claim.sampleTimeMs == 90);
    assert(roster.PlayerSnapshot(two).values.buttons == (menu | right));
    assert(roster.PlayerSnapshot(one).values.buttons == 0x2000);
    roster.Update(std::array{claimTwo, second}, 100, true);
    assert(roster.LastAssignment().revision == claim.revision);

    const PadObservation claimOne{padOne, {.buttons = menu | left}};
    roster.Update(std::array{second}, 110, true);
    roster.Update(std::array{claimOne, second}, 120, true);
    assert(roster.DeviceFor(two) == idOne && roster.LastAssignment().revision == claim.revision);
    roster.Update(std::array{first, second}, 130, true);
    roster.Update(std::array{PadObservation{padOne, {.buttons = menu | left | right}}, second}, 140, true);
    assert(roster.DeviceFor(two) == idOne && roster.LastAssignment().revision == claim.revision);

    assert(roster.UnassignDevice(idTwo));
    assert(roster.PlayerSnapshot(one).id == 0 && !roster.PlayerSnapshot(one).connected);
    roster.Update(std::array{first, second, third}, 150);
    assert(roster.PlayerSnapshot(one).id == 0 && roster.ReadSnapshot(idTwo).connected);
    assert(roster.AssignDevice(idTwo, one));
    assert(roster.PlayerSnapshot(one).values.buttons == 0x2000);
    assert(roster.DeviceFor(two) == idOne);

    // Two disconnected assignments remain reserved while many peers come and go.
    roster.Update({}, 160);
    for (ProviderKey next = 1000; next < 1100; next += 4) {
        const auto nan = std::numeric_limits<float>::quiet_NaN();
        const std::array crowded{
            PadObservation{next, {.rightTrigger = -2, .leftX = nan}},
            PadObservation{next + 1, {}}, PadObservation{next + 2, {}},
            PadObservation{next + 3, {}}, PadObservation{next + 4, {}},
        };
        roster.Update(crowded, next);
        assert(roster.DeviceFor(one) == idTwo && roster.DeviceFor(two) == idOne);
        assert(!roster.PlayerSnapshot(one).connected && !roster.PlayerSnapshot(two).connected);
        unsigned connected = 0;
        for (const auto device : roster.EnumerateDevices()) {
            if (!device) continue;
            ++connected;
            assert(roster.ReadSnapshot(device).values.leftX == 0);
            assert(roster.ReadSnapshot(device).values.rightTrigger == 0);
        }
        assert(connected == 4);
    }
    roster.Update(std::array{first, second}, 1200);
    assert(roster.PlayerSnapshot(one).id == idTwo && roster.PlayerSnapshot(one).generation == 3);
    assert(roster.PlayerSnapshot(two).id == idOne && roster.PlayerSnapshot(two).generation == 7);
    std::puts("Two-controller roster passed");
}
