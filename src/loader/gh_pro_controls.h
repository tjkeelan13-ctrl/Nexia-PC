// Controller input policy. Source bits use the profile file's stable button order.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <cstdlib>
#include <string>
#include <string_view>

namespace ghcontrols {
constexpr int ButtonCount = 16;
using Modifiers = std::array<uint8_t, ButtonCount>; // 0 for none; otherwise source + 1
constexpr uint16_t Bit(int source) { return uint16_t(1u << source); }
constexpr bool ValidPair(int primary, int modifier)
{
    // Menu+View opens the guide and is reserved on every game.
    return primary >= 0 && primary < ButtonCount && modifier >= 0 && modifier < ButtonCount &&
        primary != modifier && !(primary == 12 && modifier == 13) && !(primary == 13 && modifier == 12);
}

// Scope a local launch to the complete picker entry, including its executable.
// Never persist the path. Steam titles use their stable app id instead.
inline uint32_t LocalKey(std::wstring_view guest)
{
    uint32_t key = 2166136261u;
    for (wchar_t c : guest) {
        key ^= uint32_t(c==L'/' ? L'\\' : std::towlower(c));
        key *= 16777619u;
    }
    return key ? key : 1;
}
inline std::wstring ScopeName(uint32_t game, bool steam, int player)
{
    return std::wstring(steam ? L"s" : L"l") + std::to_wstring(game) +
           (player==0 ? L"-active.txt" : player==2 ? L"-2.txt" : L"-1.txt");
}
inline std::string KeyTarget(int vk)
{
    constexpr char hex[] = "0123456789abcdef";
    std::string encoded = "key 0x00";
    encoded[6] = hex[(vk >> 4)&15];
    encoded[7] = hex[vk&15];
    return encoded;
}
inline int ReadKey(const char* key)
{
    if (!key || !key[0]) return 0;
    if (!key[1]) {
        if (*key>='a' && *key<='z') return *key-'a'+'A';
        if ((*key>='A' && *key<='Z') || (*key>='0' && *key<='9')) return *key;
    }
    char* end = nullptr;
    const long value = std::strtol(key,&end,0);
    return *end==0 && value>0 && value<256 ? int(value) : 0;
}

inline bool ProfileId(std::string_view id)
{
    return !id.empty() && id.size()<32 && id.find_first_not_of(
        "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_") == id.npos;
}
inline bool ReadChoice(std::string_view bytes, char (&id)[32], int& enabled)
{
    if (bytes.size()<2 || (bytes[0]!='+' && bytes[0]!='-') || !ProfileId(bytes.substr(1))) return false;
    std::copy(bytes.begin()+1,bytes.end(),id);
    id[bytes.size()-1]=0;
    enabled=bytes[0]=='+';
    return true;
}

struct Buttons {
    uint16_t single{}, combo{}, newSingle{}, newCombo{};
};

// Bindings use modifier-first ordering. A modifier's own action becomes a tap on
// release, so pressing a combination never also fires that modifier's normal action.
class Chords {
public:
    void Reset() { *this = {}; }
    // Keep keys whose owner did not change, including the press edge of
    // single-shot controls. Block other held inputs until release as usual.
    void Transfer(uint16_t keep, uint16_t held) {
        if (!sampled || !keep) { Reset(); return; }
        previous &= keep;
        usedMods &= keep;
        latched &= keep;
        lastSingle &= keep;
        lastCombo &= keep;
        blocked = (blocked & keep) | (held & ~keep);
    }
    Buttons Poll(uint16_t raw, const Modifiers& modifiers)
    {
        if (!sampled) { blocked = raw; sampled = true; }
        blocked &= raw;
        // Block both buttons through release even if one releases first.
        constexpr uint16_t guide = Bit(12) | Bit(13);
        if ((raw & guide) == guide) {
            blocked |= guide;
            usedMods |= guide;
        }
        const uint16_t held = raw & ~blocked;
        const uint16_t pressed = held & ~previous;
        uint16_t modButtons = 0;
        latched &= held;
        for (int source = 0; source < ButtonCount; ++source) {
            const int mod = int(modifiers[source]) - 1;
            if (!ValidPair(source, mod)) continue;
            modButtons |= Bit(mod);
            if ((pressed & Bit(source)) && (held & Bit(mod))) {
                latched |= Bit(source);
                usedMods |= Bit(mod);
            }
        }
        const uint16_t tap = (previous & ~held) & modButtons & ~usedMods & ~blocked;
        Buttons out;
        out.single = (held & ~latched & ~modButtons) | tap;
        out.combo = latched;
        out.newSingle = out.single & ~lastSingle;
        out.newCombo = out.combo & ~lastCombo;
        usedMods &= raw;
        previous = held;
        lastSingle = out.single;
        lastCombo = out.combo;
        return out;
    }
private:
    uint16_t previous{}, usedMods{}, latched{}, blocked{}, lastSingle{}, lastCombo{};
    bool sampled{};
};

// A reported cursor starts in selection mode unless the player is holding
// an action which opened a pointer menu. R3 toggles the fallback pointer.
// Ordinary right-stick drift or camera motion never changes the mode.
struct MenuFocus {
    bool active{}, visible{};
    uint16_t blockedButtons{};
    void Update(bool eligible, bool cursorReported, uint16_t singles, uint16_t pressed,
                bool pointerOnOpen=false)
    {
        constexpr uint16_t directions = Bit(8)|Bit(9)|Bit(10)|Bit(11);
        constexpr uint16_t shared = Bit(0)|Bit(1)|Bit(4)|Bit(5)|Bit(7)|directions;
        const bool nextVisible = eligible && (cursorReported || visible || (pressed & directions));
        bool next = nextVisible && (visible ? active : !pointerOnOpen);
        if (nextVisible && (pressed & Bit(7))) next = !next;
        if (nextVisible && (pressed & directions)) next = true;
        blockedButtons &= singles;
        if (next != active || visible != nextVisible)
            blockedButtons |= singles & ~pressed & shared;
        if (nextVisible && (pressed & Bit(7))) blockedButtons |= Bit(7);
        visible = nextVisible;
        active = next;
    }
};

// A diagonal on the stick should move one menu item per step. D-pad input
// uses the game's four explicit directions. Preserve the full stick in play.
inline uint16_t MenuStickDirection(int x, int y)
{
    if ((std::max)(std::abs(x),std::abs(y)) < 16000) return 0;
    if (std::abs(x) > std::abs(y)) return x < 0 ? Bit(10) : Bit(11);
    return y < 0 ? Bit(9) : Bit(8);
}

constexpr int WheelStep = 120;
constexpr int16_t WheelDelta(int16_t ticks)
{
    return int16_t(std::clamp(int(ticks)*WheelStep,-32768,32767));
}

// A menu pointer can cross a screen edge in one move. Keep the guest's
// previous clamped coordinates for normal input and for slider drags.
inline int PointerX(int origin, int dx, int width, bool wrap)
{
    if (width <= 0) return 0;
    if (!wrap) return int(std::clamp<int64_t>(int64_t(origin) + dx, 0, width));
    // Legacy clamping permits x == width. Start within the last visible pixel.
    const int64_t next = int64_t(std::clamp(origin, 0, width - 1)) + dx;
    const int x = int(next % width);
    return x < 0 ? x + width : x;
}

struct Delta { int x{}, y{}; };
class StickPointer {
public:
    void Reset() { *this = {}; }
    Delta Poll(int x, int y, int dead, int sensitivity, unsigned elapsedMs, unsigned pointerWidth = 1920)
    {
        const double length = std::hypot(double(x), double(y));
        dead = std::clamp(dead,0,30000);
        if (length <= dead) { Reset(); return {}; }
        const double unit = ((std::min)(length,32767.) - dead) / (32767.-dead);
        // Continuous near the deadzone and elapsed-time based on all render rates.
        const double speed = (0.23*unit + 0.77*unit*unit) * 1400. *
            std::clamp(sensitivity,25,200)/100.;
        // Absolute pointers use the guest's logical pixels. Preserve subpixel
        // motion when a low resolution GL surface is scaled to the TV.
        const double distance = speed * (std::min)(elapsedMs,45u)/1000. *
                                (std::clamp(pointerWidth,1u,7680u)/1920.);
        rx += distance*x/length;
        ry += distance*y/length;
        const Delta d{int(rx), int(ry)};
        rx -= d.x;
        ry -= d.y;
        return d;
    }
private:
    double rx{}, ry{};
};
} // namespace ghcontrols
