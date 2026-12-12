// USER32 key queries used by 32-bit keyboard-binding screens. Resolve the
// platform exports by name because Xbox ships a smaller USER32 than desktop.
#pragma once
#include <windows.h>
#include <algorithm>
#include <string>
#include "gh_x86_thunk.h"

namespace ghx86 {

template<void* (*Resolve)(const char*, const char*)>
struct KeyboardBeds {
    using MapFn = UINT (WINAPI*)(UINT, UINT);
    using MapExFn = UINT (WINAPI*)(UINT, UINT, HKL);
    using NameWFn = int (WINAPI*)(LONG, wchar_t*, int);
    using NameAFn = int (WINAPI*)(LONG, char*, int);

    static UINT Map(UINT code, UINT mode, HKL layout, bool extended, bool ansi)
    {
        static const auto mapW = reinterpret_cast<MapFn>(Resolve("user32.dll", "MapVirtualKeyW"));
        static const auto mapA = reinterpret_cast<MapFn>(Resolve("user32.dll", "MapVirtualKeyA"));
        static const auto exW = reinterpret_cast<MapExFn>(Resolve("user32.dll", "MapVirtualKeyExW"));
        static const auto exA = reinterpret_cast<MapExFn>(Resolve("user32.dll", "MapVirtualKeyExA"));
        if (extended && ansi && exA) return exA(code, mode, layout);
        if (!extended && ansi && mapA) return mapA(code, mode);
        UINT value = 0;
        if (extended && exW) value = exW(code, mode, layout);
        else if (mapW) value = mapW(code, mode);
        if (!ansi || mode != 2 /* MAPVK_VK_TO_CHAR */ || !value) return value;

        const wchar_t character = static_cast<wchar_t>(value);
        char encoded = 0;
        if (WideCharToMultiByte(CP_ACP, 0, &character, 1, &encoded, 1, nullptr, nullptr) != 1) return 0;
        return (value & 0x80000000u) | static_cast<unsigned char>(encoded);
    }

    // Use physical set-1 key names only when the layout has no answer. Some
    // console USER32 builds expose the exports but fail individual requests.
    static UINT StandardKey(UINT scan, bool extended)
    {
        if (extended) {
            switch (scan) {
            case 0x1c: return VK_RETURN; case 0x1d: return VK_RCONTROL;
            case 0x35: return VK_DIVIDE; case 0x37: return VK_SNAPSHOT;
            case 0x38: return VK_RMENU; case 0x47: return VK_HOME; case 0x48: return VK_UP;
            case 0x49: return VK_PRIOR; case 0x4b: return VK_LEFT; case 0x4d: return VK_RIGHT;
            case 0x4f: return VK_END; case 0x50: return VK_DOWN; case 0x51: return VK_NEXT;
            case 0x52: return VK_INSERT; case 0x53: return VK_DELETE;
            default: return 0;
            }
        }
        if (scan >= 2 && scan <= 11) return "1234567890"[scan-2];
        if (scan >= 0x10 && scan <= 0x19) return "QWERTYUIOP"[scan-0x10];
        if (scan >= 0x1e && scan <= 0x26) return "ASDFGHJKL"[scan-0x1e];
        if (scan >= 0x2c && scan <= 0x32) return "ZXCVBNM"[scan-0x2c];
        if (scan >= 0x3b && scan <= 0x44) return VK_F1 + scan-0x3b;
        switch (scan) {
        case 1: return VK_ESCAPE; case 0x0e: return VK_BACK; case 0x0f: return VK_TAB;
        case 0x1c: return VK_RETURN; case 0x1d: return VK_LCONTROL;
        case 0x2a: return VK_LSHIFT; case 0x36: return VK_RSHIFT;
        case 0x37: return VK_MULTIPLY; case 0x38: return VK_LMENU;
        case 0x39: return VK_SPACE; case 0x3a: return VK_CAPITAL;
        case 0x45: return VK_NUMLOCK; case 0x46: return VK_SCROLL;
        case 0x57: return VK_F11; case 0x58: return VK_F12;
        default: return 0;
        }
    }

    static std::wstring FallbackName(LONG flags)
    {
        const UINT scan = (static_cast<UINT>(flags) >> 16) & 255;
        const bool extended = (flags & (1u << 24)) != 0;
        const bool generic = (flags & (1u << 25)) != 0;
        UINT vk = Map(scan | (extended ? 0xe000u : 0), 3 /* MAPVK_VSC_TO_VK_EX */, nullptr, false, false);
        if (!vk) vk = StandardKey(scan, extended);
        if (!vk && !extended) {
            // Physical punctuation keys include the common console and
            // previous/next equipment binds. Prefer the actual layout above.
            switch (scan) {
            case 0x0c: return L"-"; case 0x0d: return L"=";
            case 0x1a: return L"["; case 0x1b: return L"]";
            case 0x27: return L";"; case 0x28: return L"'";
            case 0x29: return L"`"; case 0x2b: return L"\\";
            case 0x33: return L","; case 0x34: return L"."; case 0x35: return L"/";
            }
        }
        // Some layouts map both the keypad and the dedicated navigation key
        // to VK_UP, VK_HOME, etc. Their key names still distinguish the pad.
        if (!extended && scan >= 0x47 && scan <= 0x53) {
            constexpr const wchar_t* keypad[] = { L"Num 7", L"Num 8", L"Num 9", L"Num -",
                L"Num 4", L"Num 5", L"Num 6", L"Num +", L"Num 1", L"Num 2", L"Num 3", L"Num 0", L"Num Del" };
            return keypad[scan - 0x47];
        }
        if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::wstring(1, static_cast<wchar_t>(vk));
        if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
        if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return L"Num " + std::to_wstring(vk - VK_NUMPAD0);
        switch (vk) {
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return !generic && vk == VK_RSHIFT ? L"Right Shift" : L"Shift";
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return !generic && extended ? L"Right Ctrl" : L"Ctrl";
        case VK_MENU: case VK_LMENU: case VK_RMENU: return !generic && extended ? L"Right Alt" : L"Alt";
        case VK_RETURN: return extended ? L"Num Enter" : L"Enter";
        case VK_ESCAPE: return L"Esc";          case VK_BACK: return L"Backspace";
        case VK_TAB: return L"Tab";             case VK_SPACE: return L"Space";
        case VK_LEFT: return L"Left";           case VK_RIGHT: return L"Right";
        case VK_UP: return L"Up";               case VK_DOWN: return L"Down";
        case VK_PRIOR: return L"Page Up";       case VK_NEXT: return L"Page Down";
        case VK_HOME: return L"Home";           case VK_END: return L"End";
        case VK_DELETE: return L"Delete";       case VK_INSERT: return L"Insert";
        case VK_CAPITAL: return L"Caps Lock";   case VK_NUMLOCK: return L"Num Lock";
        case VK_SCROLL: return L"Scroll Lock";  case VK_PAUSE: return L"Pause";
        case VK_SNAPSHOT: return L"Print Screen";
        case VK_DIVIDE: return L"Num /";         case VK_MULTIPLY: return L"Num *";
        }
        const UINT ch = vk ? Map(vk, 2 /* MAPVK_VK_TO_CHAR */, nullptr, false, false) : 0;
        // A dead-key indicator occupies bit 31. Avoid inventing a glyph/name.
        return ch >= 0x20 && ch <= 0xfffe ? std::wstring(1, static_cast<wchar_t>(ch)) : std::wstring{};
    }

    static int WideName(LONG flags, wchar_t* out, int capacity)
    {
        static const auto native = reinterpret_cast<NameWFn>(Resolve("user32.dll", "GetKeyNameTextW"));
        if (!out || capacity <= 0) return 0;
        out[0] = 0;
        if (capacity == 1) return 0;
        if (native) {
            const int n = native(flags,out,capacity);
            if (n > 0 && n < capacity && out[0]) { out[n] = 0; return n; }
        }
        const auto label = FallbackName(flags);
        const size_t count = (std::min)(label.size(), static_cast<size_t>(capacity - 1));
        std::copy_n(label.data(), count, out);
        out[count] = L'\0';
        return static_cast<int>(count);
    }

    static int AnsiName(LONG flags, char* out, int capacity)
    {
        static const auto native = reinterpret_cast<NameAFn>(Resolve("user32.dll", "GetKeyNameTextA"));
        if (!out || capacity <= 0) return 0;
        out[0] = 0;
        if (capacity == 1) return 0;
        if (native) {
            const int n = native(flags,out,capacity);
            if (n > 0 && n < capacity && out[0]) { out[n] = 0; return n; }
        }
        out[0] = '\0';
        wchar_t wide[256];
        int chars = WideName(flags, wide, 256);
        // Only copy complete characters when a localized name exceeds the
        // guest's byte buffer. Win32's reported count excludes the terminator.
        while (chars > 0) {
            const int bytes = WideCharToMultiByte(CP_ACP, 0, wide, chars, nullptr, 0, nullptr, nullptr);
            if (bytes && bytes < capacity) {
                const int written = WideCharToMultiByte(CP_ACP, 0, wide, chars, out, capacity - 1, nullptr, nullptr);
                out[written] = '\0';
                return written;
            }
            --chars;
            if (chars && wide[chars] >= 0xdc00 && wide[chars] <= 0xdfff) --chars;
        }
        return 0;
    }

    static void Register(ThunkRegistry& r)
    {
        GH_X86_BED(r, "user32.dll", "MapVirtualKeyA", 8,
            [](Machine&, const uint32_t* a) -> uint64_t { return Map(a[0], a[1], nullptr, false, true); });
        GH_X86_BED(r, "user32.dll", "MapVirtualKeyW", 8,
            [](Machine&, const uint32_t* a) -> uint64_t { return Map(a[0], a[1], nullptr, false, false); });
        GH_X86_BED(r, "user32.dll", "MapVirtualKeyExA", 12,
            [](Machine&, const uint32_t* a) -> uint64_t { return Map(a[0], a[1], (HKL)(uintptr_t)a[2], true, true); });
        GH_X86_BED(r, "user32.dll", "MapVirtualKeyExW", 12,
            [](Machine&, const uint32_t* a) -> uint64_t { return Map(a[0], a[1], (HKL)(uintptr_t)a[2], true, false); });
        GH_X86_BED(r, "user32.dll", "GetKeyNameTextA", 12,
            [](Machine&, const uint32_t* a) -> uint64_t { return AnsiName(static_cast<LONG>(a[0]), (char*)(uintptr_t)a[1], static_cast<int>(a[2])); });
        GH_X86_BED(r, "user32.dll", "GetKeyNameTextW", 12,
            [](Machine&, const uint32_t* a) -> uint64_t { return WideName(static_cast<LONG>(a[0]), (wchar_t*)(uintptr_t)a[1], static_cast<int>(a[2])); });
    }
};

} // namespace ghx86
