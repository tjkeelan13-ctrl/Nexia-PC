// Original Nexia interface cues. No recordings or external samples are used.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ghdashsound {
enum class Cue { Focus, Select, Back, Tab };
inline constexpr unsigned Rate = 24000;
struct Clip {
    std::array<int16_t, Rate / 4> samples{};
    unsigned count = 0;
};

// A short glassy tap for focus, a rising or falling pair for entering/leaving,
// and a soft filtered sweep for a lateral move. Each has a click-free envelope.
inline Clip Render(Cue cue)
{
    struct Note { unsigned ms; double start, end, overtone, noise, level; };
    constexpr Note notes[] = {
        {65, 760, 525, 1.67, .045, .13}, {145, 425, 715, 1.50, .020, .20},
        {125, 670, 375, 1.50, .024, .17}, {195, 315, 580, 1.33, .120, .18}
    };
    const auto& n = notes[static_cast<unsigned>(cue)];
    Clip clip;
    clip.count = Rate * n.ms / 1000;
    uint32_t seed = 0x720cc4abu;
    double phase = 0, tone = 0, air = 0;
    for (unsigned i = 0; i < clip.count; ++i) {
        const double u = double(i) / (clip.count - 1);
        const double frequency = n.start + (n.end - n.start) * u;
        const double attack = (std::min)(1., double(i) / (Rate * .004));
        const double tail = 1. - u;
        const double gain = n.level * attack * tail * tail;
        seed = 1664525u * seed + 1013904223u;
        air += .18 * ((double(seed) / UINT32_MAX * 2. - 1.) - air);
        clip.samples[i] = static_cast<int16_t>(32767. * gain *
            (.66 * std::sin(phase) + .25 * std::sin(tone) + n.noise * air * tail));
        phase += 6.283185307179586 * frequency / Rate;
        tone += 6.283185307179586 * frequency * n.overtone / Rate;
    }
    return clip;
}

// A different cue may be the first input after an endpoint disappears.
struct PlaybackDeadlines {
    std::array<uint64_t, 4> checkAt{};

    void Submitted(Cue cue, uint64_t now) {
        checkAt[static_cast<unsigned>(cue)] = now + 1000; // Longest cue is under 200 ms.
    }

    template<class IsQueued>
    bool Stalled(uint64_t now, IsQueued queued) {
        for (unsigned i = 0; i < checkAt.size(); ++i) {
            if (!checkAt[i] || now < checkAt[i]) continue;
            if (queued(i)) return true;
            checkAt[i] = 0;
        }
        return false;
    }
};

// Coalesce rapid mouse-motion events. A pending click/back/sweep takes priority
// over a later hover while the audio device is being acquired.
struct Mailbox {
    Cue cue = Cue::Focus;
    bool pending = false;
    void Post(Cue next) {
        if (!pending || next != Cue::Focus) cue = next;
        pending = true;
    }
    bool Take(Cue& next) {
        if (!pending) return false;
        next = cue;
        pending = false;
        return true;
    }
};
} // namespace ghdashsound
