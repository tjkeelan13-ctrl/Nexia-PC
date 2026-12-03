// Frame-rate independent transitions for the launcher's focus and pointer feedback.
#pragma once

#include <cstdint>

namespace ghuimotion {

inline constexpr unsigned durationMs = 150;

inline float Ease(uint64_t elapsed)
{
    if (elapsed >= durationMs) return 1.f;
    const float left = 1.f - static_cast<float>(elapsed) / durationMs;
    return 1.f - left * left * left;
}

struct Transition {
    uint64_t since = 0;
    float from = 0.f;
    bool target = false;

    float Value(uint64_t now) const
    {
        const float to = target ? 1.f : 0.f;
        return from + (to - from) * Ease(now >= since ? now - since : 0);
    }

    float Update(uint64_t now, bool active)
    {
        if (active != target) {
            from = Value(now);
            target = active;
            since = now;
        }
        return Value(now);
    }
};

inline bool Contains(float x, float y, float left, float top, float right, float bottom)
{
    return x >= left && x < right && y >= top && y < bottom;
}

enum class Part : unsigned { Row, Cover, Tab, Theme, Setting, Home, Choice, Search, Hint };

// Only moving or focused items occupy slots. A long library and rapid scrolling
// cannot grow the working set. A control returning after a page/scroll change
// starts at rest even if it reuses a rectangle from the last view.
class Items {
    struct Slot {
        uint64_t key = 0, seen = 0;
        Transition motion{};
    };
    Slot slots[16]{};
    uint64_t frame = 0, now = 0;
    uint32_t page = 0;
public:
    void Begin(uint64_t time, const wchar_t* name)
    {
        uint32_t next = 2166136261u;
        if (name) for (; *name; ++name) next = (next ^ static_cast<uint32_t>(*name)) * 16777619u;
        if (next != page) {
            for (auto& slot : slots) slot = {};
            page = next;
        }
        now = time;
        ++frame;
    }

    float Sample(Part part, unsigned id, bool active)
    {
        const uint64_t key = (uint64_t(static_cast<unsigned>(part) + 1) << 32) | id;
        Slot* freeSlot = nullptr;
        for (auto& slot : slots) {
            if (slot.key == key && frame - slot.seen <= 1) {
                slot.seen = frame;
                const float v = slot.motion.Update(now, active);
                if (!active && v == 0.f) slot = {};
                return v;
            }
            if (!freeSlot || slot.seen < freeSlot->seen) freeSlot = &slot;
        }
        if (!active) return 0.f;
        *freeSlot = {key, frame, {now, 0.f, true}};
        return 0.f;
    }
};

// The guide copies pre-baked textures. Reveal the selected bake over the idle
// one for a short transition without creating textures on a game's present path.
struct Guide {
    int page = -1, item = -1;
    uint64_t since = 0;
    float Reveal(int newPage, int index, uint64_t now)
    {
        if (newPage != page || index != item) {
            page = newPage;
            item = index;
            since = now;
        }
        return .14f + .86f * Ease(now >= since ? now - since : 0);
    }
};
} // namespace ghuimotion
