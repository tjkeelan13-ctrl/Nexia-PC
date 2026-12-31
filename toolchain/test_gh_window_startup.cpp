// Windows x64 regression for a GLFW-style procedure that reads its context on focus.
// Build with toolchain/nexia/test-window-startup.py.
#define NOMINMAX
#include <windows.h>
#include <xinput.h>
#include <intrin.h>
#include <algorithm>
#include <filesystem>
#include <memory>
#include <thread>
#include "gh_repo.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "gh_injected_messages.h"
#include "gh_pro_controls.h"
#include "gh_test_window_profile.inc"

static const HWND kFakeHwnd = (HWND)(uintptr_t)0x477a01;
static WNDPROC g_guestWndProc = nullptr;
static DWORD g_guestWndTid;
static LONG_PTR g_fakeWndUser, g_fakeWndStyle, g_fakeWndExStyle;
static std::mutex g_kmMutex;
static std::deque<MSG> g_kmQueue;
static LONG g_kmCurX, g_kmCurY, g_winW = 640, g_winH = 480;
static bool g_kmActive, g_vkDown[256];
static int g_kmPrevButtons;
static unsigned g_kmNetEvents;
static constexpr size_t kKmQueueCap = 512;
static std::atomic<bool> g_mouseInPointer{};
static constexpr UINT32 kGhPointerId = 1;
struct GhRawEv { RAWINPUT ri; bool used; };
static std::map<uintptr_t, GhRawEv> g_rawEvents;
static uintptr_t g_rawNextHandle = 0x7a000001;
static const HANDLE g_rawMouseDev = reinterpret_cast<HANDLE>(0x1d000001);
static const HANDLE g_rawKbdDev = reinterpret_cast<HANDLE>(0x1d000002);
static std::mutex g_rawMutex;
static unsigned g_rawPushed, g_rawServed;
static constexpr auto kLocalState = L".\\";
static bool ReadWholeFile(const std::wstring&, std::vector<uint8_t>&, bool) { return false; }
static void Diag(const std::string&) {}
static std::string Hex(uint64_t) { return {}; }
static void ClickDiagDispatch(const MSG*, const char*) {}
static int rawInputBits;
static int GhRawInput() { return rawInputBits; }
#define RECON_ONCE(tag) ((void)0)
#define RECON_COUNT(tag) ((void)0)
static void GhCfgTrace(const wchar_t*, const char*, unsigned, unsigned, const char*) {}
static bool GhTitleKnobDefault(const wchar_t* file, unsigned* value, const char** source) {
    if (wcscmp(file, L"gh_window_creation.txt") != 0) return false;
    *value = kProfileWindowCreation;
    *source = "title";
    return true;
}
namespace ghcollect { enum class TraceEvent { WindowClassRegistered, WindowHandleReturned }; }
namespace ghwnd2 {
struct Wnd { WNDPROC proc; };
static HWND Create(const std::wstring&, int, int) { return nullptr; }
static bool Find(HWND, Wnd*) { return false; }
static bool BeginDestroy(HWND, Wnd*) { return false; }
static void Destroy(HWND) {}
static bool Peek(LPMSG, HWND, UINT, UINT, UINT, bool*) { return false; }
}
static bool GhInputFilterMerged();
static bool GhInputGamePointer();
static uint32_t GhGuestMenuCapture();
#define GH_LAUNCHER
#include "gh_test_window_beds.inc"
#undef GH_LAUNCHER

// Feed XInput samples into the production profile interpreter. The title, pad,
// filesystem and the platform sampling endpoints are fixtures. Event delivery and polling
// use the same beds and queue as the launcher.
struct GhTitle { unsigned steamAppId; std::string input; };
static GhTitle* g_title;
static bool g_customRun, g_overlayOpen, g_synSticky, g_guestRunning = true, g_padConnected = true;
static std::atomic<bool> g_kmRemapOn{}, g_kmPadPointer{}, g_guestInputReady{}, g_guestCursorNull{}, g_guestCursorReported{};
static std::atomic<int> g_guestCursorCount{};
static std::wstring g_guestRootDir;
static std::mutex g_padMutex;
static XINPUT_GAMEPAD g_padState{};
struct GhWgiPadReading {
    uint64_t Timestamp{};
    unsigned Buttons{};
    double LeftTrigger{}, RightTrigger{}, LeftThumbstickX{}, LeftThumbstickY{}, RightThumbstickX{}, RightThumbstickY{};
};
namespace ghdiag { enum class Cause { SavedProfileUnavailable }; }
static void GhRecordDiagnostic(ghdiag::Cause) { assert(false); }
static void EnsureRealDir(const std::wstring& p) { std::filesystem::create_directories(p); }
static void EnsureParentOf(const std::wstring& p) { EnsureRealDir(std::filesystem::path(p).parent_path().wstring()); }
static bool ReadWholeFile(const std::wstring& p, std::vector<uint8_t>& b) { return ghrepo::ReadFileAll(p,b,256*1024); }
static std::wstring GhResolveGuestFilePath(const wchar_t* p) { return std::filesystem::absolute(p).wstring(); }
#include "gh_input.h"

#define GH_LAUNCHER
#define GH_XI_COUNT(tag) ((void)0)
static DWORD g_padPacket;
#include "gh_test_window_xinput.inc"

// The production WGI hook sees two independent devices plus the host sampler.
// Only the device endpoint, COM identity and optional injection are fixtures.
static GhWgiPadReading physicalWgi;
static int selectedPad, secondPad;
struct GhWgiMenuOwner {
    void* gamepad = &selectedPad;
    static bool IsReading(void* owner, void* device) { return owner == device; }
};
static GhWgiMenuOwner g_wgiMenuOwner;
static bool g_wgiHostPoll, injectWgi;
static int mergeCount;
static bool GhWgiInjectOn() { return injectWgi; }
static void GhWgiMergeSynth(GhWgiPadReading* out) {
    ++mergeCount;
    out->RightThumbstickX = 1.;
}
static auto g_realWgiPadRead = +[](void*, GhWgiPadReading* out) -> HRESULT { *out=physicalWgi; return S_OK; };
static uintptr_t g_wgiGuestThis, g_wgiCallerRa;
static void* g_wgiFrameARA;
static uintptr_t GhGuestRbx() { return 0; }
#include "gh_test_window_wgi.inc"
#undef GH_LAUNCHER

struct Context { bool focused, submenu; int item, page, activated, backs, tab; };
static Context context;
static std::vector<UINT> lifecycle;

// The desktop renderer stores the last move, then handles a button callback
// which carries a button and state but no coordinates. Emulate both that
// sequence and a callback which polls the cursor independently.
static bool trackPointer;
static std::vector<UINT> pointerEvents;
static POINT lastMove, pressedAt, releasedAt;
static int mouseDowns, mouseUps;
static void RecordPointer(UINT msg, WPARAM wp, LPARAM lp) {
    if (!trackPointer || (msg!=WM_MOUSEMOVE && msg!=WM_LBUTTONDOWN && msg!=WM_LBUTTONUP)) return;
    POINT p{};
    assert(Bed_GetCursorPos(&p));
    assert(p.x == SHORT(LOWORD(lp)) && p.y == SHORT(HIWORD(lp)));
    assert((Bed_GetKeyState(VK_LBUTTON)<0)==bool(wp&MK_LBUTTON));
    BYTE keys[256]{};
    assert(Bed_GetKeyboardState(keys) && bool(keys[VK_LBUTTON]&0x80)==bool(wp&MK_LBUTTON));
    pointerEvents.push_back(msg);
    if (msg==WM_MOUSEMOVE) lastMove=p;
    if (msg==WM_LBUTTONDOWN) {
        assert(wp&MK_LBUTTON);
        assert(lastMove.x==p.x && lastMove.y==p.y);
        pressedAt=p;
        ++mouseDowns;
    }
    if (msg==WM_LBUTTONUP) {
        assert(!(wp&MK_LBUTTON));
        releasedAt=p;
        ++mouseUps;
    }
}

static LRESULT CALLBACK FixtureProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    RecordPointer(msg,wp,lp);
    if (msg == WM_KEYDOWN) {
        switch (wp) {
        case VK_UP:    --context.item; break;
        case VK_DOWN:  ++context.item; break;
        case VK_LEFT:  --context.page; break;
        case VK_RIGHT: ++context.page; break;
        case VK_RETURN: assert(!context.submenu); context.submenu = true; ++context.activated; break;
        case VK_ESCAPE: assert(context.submenu); context.submenu = false; ++context.backs; break;
        case VK_TAB:
            if (Bed_GetKeyState(VK_CONTROL) < 0) context.tab += Bed_GetKeyState(VK_SHIFT) < 0 ? -1 : 1;
            break;
        }
    }
    if (msg == WM_NCCREATE) {
        auto cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
        assert(cs && cs->lpCreateParams == &context);
        Bed_SetWindowLongPtrW(h, 0, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    if (msg == WM_SETFOCUS) {
        auto user = reinterpret_cast<Context*>(Bed_GetWindowLongPtrW(h, 0));
        assert(user == &context);
        user->focused = true;
    }
    if (msg == WM_NCCREATE || msg == WM_CREATE || msg == WM_SETFOCUS ||
        msg == WM_DESTROY || msg == WM_NCDESTROY) lifecycle.push_back(msg);
    return Bed_DefWindowProcW(h, msg, wp, lp);
}

static void sample(WORD buttons = 0, SHORT x = 0, SHORT y = 0) {
    g_padState = {};
    g_padState.wButtons = buttons;
    g_padState.sThumbLX = x;
    g_padState.sThumbLY = y;
    GhInputApply();
}

static void checkKey(HWND h, UINT vk, bool down, bool extended) {
    MSG peek{}, msg{};
    const UINT type = down ? WM_KEYDOWN : WM_KEYUP;
    assert(Bed_PeekMessageW(&peek, h, type, type, PM_NOREMOVE));
    assert(Bed_PeekMessageW(&msg, h, type, type, PM_REMOVE));
    assert(peek.message == type && peek.wParam == vk && peek.lParam == msg.lParam);
    assert(msg.hwnd == h && msg.message == type && msg.wParam == vk);
    const auto bits = static_cast<uint32_t>(msg.lParam);
    assert(LOWORD(bits) == 1 && ((bits >> 24) & 1u) == extended);
    assert((bits >> 30) == (down ? 0u : 3u));
    BYTE keyboard[256]{};
    assert(Bed_GetKeyboardState(keyboard));
    assert((Bed_GetAsyncKeyState(vk) < 0) == down && (Bed_GetKeyState(vk) < 0) == down);
    assert(keyboard[vk] == (down ? 0x80 : 0));
    const UINT scan = (bits >> 16) & 0xff;
    assert(scan != 0);
    Bed_DispatchMessageW(&msg);
    if (!(rawInputBits & 4)) return;
    assert(Bed_PeekMessageW(&msg, h, WM_INPUT, WM_INPUT, PM_REMOVE));
    const auto handle = reinterpret_cast<HRAWINPUT>(msg.lParam);
    UINT len = 0;
    assert(Bed_GetRawInputData(handle, RID_INPUT, nullptr, &len, sizeof(RAWINPUTHEADER)) == 0);
    assert(len == sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD));
    RAWINPUT raw{};
    UINT shortLen = len - 1;
    assert(Bed_GetRawInputData(handle, RID_INPUT, &raw, &shortLen, sizeof(RAWINPUTHEADER)) == UINT(-1));
    assert(Bed_GetRawInputData(handle, RID_INPUT, &raw, &len, sizeof(RAWINPUTHEADER)) == len);
    assert(raw.header.dwSize == len);
    assert(raw.header.dwType == RIM_TYPEKEYBOARD && raw.header.hDevice == g_rawKbdDev);
    assert(raw.data.keyboard.VKey == vk && raw.data.keyboard.Message == type && raw.data.keyboard.MakeCode == scan);
    assert(raw.data.keyboard.Flags == ((down ? RI_KEY_MAKE : RI_KEY_BREAK) | (extended ? RI_KEY_E0 : 0)));
    assert(Bed_GetRawInputData(handle, RID_INPUT, nullptr, &len, sizeof(RAWINPUTHEADER)) == 0 && !len);
}

// Invoke the x86 import callback through its real 32-bit argument ABI. Keep
// the fixture's buffers below 4 GiB, just as the translated guest must.
static void testRawWidths(HWND h) {
    BYTE* guest = nullptr;
    for (uintptr_t base = 0x20000000; !guest && base < 0x30000000; base += 0x10000)
        guest = static_cast<BYTE*>(VirtualAlloc(reinterpret_cast<void*>(base), 4096,
                                                 MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    assert(guest);
    auto* size = reinterpret_cast<UINT*>(guest);
    BYTE* payload = guest + 8;
    const auto address = [](void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); };
    Machine machine;
    for (bool keyboard : {false, true}) {
        if (keyboard) PushRawKeyboard(VK_UP, 0x48, true, true);
        else PushRawMouse(RI_MOUSE_WHEEL, WHEEL_DELTA, 4, -3);
        MSG msg{};
        assert(Bed_PeekMessageW(&msg, h, WM_INPUT, WM_INPUT, PM_REMOVE));
        uint32_t args[]{static_cast<uint32_t>(msg.lParam), RID_HEADER, 0, address(size), 16};
        assert(readX86RawInput(machine, args) == 0 && *size == 16);
        const UINT packetSize = 16 + (keyboard ? sizeof(RAWKEYBOARD) : sizeof(RAWMOUSE));
        args[2] = address(payload);
        assert(readX86RawInput(machine, args) == 16);
        const auto* fields = reinterpret_cast<const uint32_t*>(payload);
        assert(fields[0] == (keyboard ? RIM_TYPEKEYBOARD : RIM_TYPEMOUSE) && fields[1] == packetSize);
        assert(fields[2] == address(keyboard ? g_rawKbdDev : g_rawMouseDev) && fields[3] == RIM_INPUT);
        args[1] = RID_INPUT;
        args[2] = 0;
        assert(readX86RawInput(machine, args) == 0 && *size == packetSize);
        args[2] = address(payload);
        *size = packetSize - 1;
        memset(payload, 0xbc, packetSize + 1);
        assert(readX86RawInput(machine, args) == UINT(-1) && payload[0] == 0xbc);
        *size = packetSize;
        assert(readX86RawInput(machine, args) == packetSize && payload[packetSize] == 0xbc);
        assert(fields[1] == packetSize);
        if (keyboard) {
            const auto& key = *reinterpret_cast<const RAWKEYBOARD*>(payload + 16);
            assert(key.VKey == VK_UP && key.MakeCode == 0x48 && key.Flags == RI_KEY_E0);
        } else {
            const auto& mouse = *reinterpret_cast<const RAWMOUSE*>(payload + 16);
            assert(mouse.lLastX == 4 && mouse.lLastY == -3 && mouse.usButtonData == WHEEL_DELTA);
        }
        args[2] = 0;
        assert(readX86RawInput(machine, args) == 0 && !*size);
        UINT buffered = 1;
        assert(Bed_GetRawInputBuffer(nullptr, &buffered, sizeof(RAWINPUTHEADER)) == 0 && !buffered);
    }
    assert(VirtualFree(guest, 0, MEM_RELEASE));
    std::puts("x86 raw input: size and header probes preserve packets for the full guest-width read");
}

static void testGuestMenu(HWND h) {
    GhTitle fixture{0, "builtin-off"};
    g_title = &fixture;
    GhInputOnGuestStart(0, L".", L"fixture.exe");
    g_guestInputReady = true;
    assert(!g_kmRemapOn);
    g_overlayOpen = true;
    sample(XINPUT_GAMEPAD_A);
    GhSetGuestMenuMode(ghguestmenu::Mode::Focus);
    g_overlayOpen = false;
    sample(XINPUT_GAMEPAD_A);
    MSG held{};
    assert(!Bed_PeekMessageW(&held, h, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE));
    g_nexiaFilteredPump = true;
    sample();
    MSG unused{};
    XINPUT_STATE native{};
    assert(Bed_XInputGetState(0, &native) == ERROR_SUCCESS && !native.Gamepad.wButtons);
    auto empty = [&] { assert(!Bed_PeekMessageW(&unused, h, 0, 0, PM_REMOVE)); };
    auto press = [&](WORD buttons, SHORT x, SHORT y, UINT vk, bool extended) {
        sample(buttons, x, y);
        checkKey(h, vk, true, extended);
        sample();
        checkKey(h, vk, false, extended);
        empty();
    };
    for (int mode : {0, 4}) {
        rawInputBits = mode;
        sample(XINPUT_GAMEPAD_DPAD_DOWN);
        bool stolen = true;
        std::thread other([&] { MSG msg{}; stolen = Bed_PeekMessageW(&msg, h, 0, 0, PM_REMOVE); });
        other.join();
        assert(!stolen);
        assert(!Bed_PeekMessageW(&unused, reinterpret_cast<HWND>(0x1234), WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE));
        assert(Bed_XInputGetState(0, &native) == ERROR_SUCCESS && !native.Gamepad.wButtons);
        checkKey(h, VK_DOWN, true, true);
        assert(context.item == 1);
        sample();
        checkKey(h, VK_DOWN, false, true);
        press(0, 0, 26000, VK_UP, true);
        press(0, 26000, 0, VK_RIGHT, true);
        press(XINPUT_GAMEPAD_DPAD_LEFT, 0, 0, VK_LEFT, true);
        press(XINPUT_GAMEPAD_A, 0, 0, VK_RETURN, false);
        assert(context.submenu);
        press(XINPUT_GAMEPAD_B, 0, 0, VK_ESCAPE, false);
        assert(!context.submenu);
        for (bool previous : {false, true}) {
            sample(previous ? XINPUT_GAMEPAD_LEFT_SHOULDER : XINPUT_GAMEPAD_RIGHT_SHOULDER);
            checkKey(h, VK_CONTROL, true, false);
            if (previous) checkKey(h, VK_SHIFT, true, false);
            checkKey(h, VK_TAB, true, false);
            assert(context.tab == (previous ? 0 : 1));
            sample();
            checkKey(h, VK_TAB, false, false);
            checkKey(h, VK_CONTROL, false, false);
            if (previous) checkKey(h, VK_SHIFT, false, false);
        }
        empty();
    }
    assert(context.item == 0 && context.page == 0 && context.activated == 2 && context.backs == 2);
    assert(g_rawPushed && g_rawPushed == g_rawServed);
    GhSetGuestMenuMode(ghguestmenu::Mode::Pointer);
    sample();
    auto mouseEvent = [&](UINT type, USHORT rawFlags) {
        MSG msg{};
        assert(Bed_PeekMessageW(&msg, h, type, type, PM_REMOVE));
        if (type == WM_MOUSEWHEEL) assert(GET_WHEEL_DELTA_WPARAM(msg.wParam) > 0);
        assert(Bed_PeekMessageW(&msg, h, WM_INPUT, WM_INPUT, PM_REMOVE));
        RAWINPUT raw{};
        UINT size = sizeof(raw);
        assert(Bed_GetRawInputData(reinterpret_cast<HRAWINPUT>(msg.lParam), RID_INPUT,
                                   &raw, &size, sizeof(RAWINPUTHEADER)) == sizeof(raw));
        assert(raw.header.dwType == RIM_TYPEMOUSE && raw.data.mouse.usButtonFlags == rawFlags);
        if (type == WM_MOUSEMOVE) assert(raw.data.mouse.lLastX > 0);
    };
    // Give the pointer one frame of elapsed movement, independent of host timer granularity.
    g_inputTick = 0;
    sample(0, 30000, 0);
    mouseEvent(WM_MOUSEMOVE, 0);
    sample();
    sample(XINPUT_GAMEPAD_LEFT_SHOULDER);
    mouseEvent(WM_MOUSEWHEEL, RI_MOUSE_WHEEL);
    sample();
    sample(XINPUT_GAMEPAD_A);
    mouseEvent(WM_LBUTTONDOWN, RI_MOUSE_LEFT_BUTTON_DOWN);
    assert(Bed_XInputGetState(0, &native) == ERROR_SUCCESS && !native.Gamepad.wButtons);
    GhSetGuestMenuMode(ghguestmenu::Mode::Gameplay);
    mouseEvent(WM_LBUTTONUP, RI_MOUSE_LEFT_BUTTON_UP);
    sample(XINPUT_GAMEPAD_A);
    assert(Bed_XInputGetState(0, &native) == ERROR_SUCCESS && !native.Gamepad.wButtons);
    sample();
    sample(XINPUT_GAMEPAD_A);
    assert(Bed_XInputGetState(0, &native) == ERROR_SUCCESS && native.Gamepad.wButtons == XINPUT_GAMEPAD_A);
    sample();
    empty();
    g_guestInputReady = false;
    g_title = nullptr;
    std::puts("Guest menu: controller samples reached the Win32 WndProc, key polling and optional raw input");
}

static void testMappedCameraTransport(HWND h) {
    GhTitle fixture{220,"builtin-wasd-vgui"};
    g_title = &fixture;
    GhInputOnGuestStart(fixture.steamAppId,L".",L"fixture.exe");
    g_guestInputReady = true;
    g_guestCursorReported = true;
    g_guestCursorNull = true;
    g_nexiaFilteredPump = false;
    rawInputBits = 0;
    sample();
    MSG msg{};
    while (Bed_PeekMessageW(&msg,h,0,0,PM_REMOVE)) {}
    assert(GhInputFilterMerged());
    for (int sign : {-1,1}) {
        g_padState = {};
        g_padState.sThumbLX = SHORT(-sign * 28000);
        g_padState.sThumbRX = SHORT(sign * 24000);
        g_inputTick = 0;
        GhInputApply();
        // First ask for only WM_INPUT. Both the movement key and WM_MOUSEMOVE
        // are earlier in the queue. A peek must not consume any of the three.
        MSG peek{};
        assert(Bed_PeekMessageW(&peek,h,WM_INPUT,WM_INPUT,PM_NOREMOVE));
        assert(Bed_PeekMessageW(&msg,h,WM_INPUT,WM_INPUT,PM_REMOVE) && msg.lParam == peek.lParam);
        RAWINPUT raw{};
        UINT bytes = sizeof(raw);
        assert(Bed_GetRawInputData((HRAWINPUT)msg.lParam,RID_INPUT,&raw,&bytes,sizeof(RAWINPUTHEADER)) == sizeof(raw));
        assert(raw.header.dwType == RIM_TYPEMOUSE && sign * raw.data.mouse.lLastX > 0);
        assert(!Bed_PeekMessageW(&msg,h,WM_INPUT,WM_INPUT,PM_REMOVE));
        const UINT strafe = sign > 0 ? 'A' : 'D';
        checkKey(h,strafe,true,false);
        assert(Bed_PeekMessageW(&msg,h,WM_MOUSEMOVE,WM_MOUSEMOVE,PM_REMOVE));
        sample();
        checkKey(h,strafe,false,false);
        assert(!Bed_PeekMessageW(&msg,h,0,0,PM_REMOVE));
    }

    // Hybrid custom layout: left stick and buttons stay native while right
    // stick is mouse look. Enable the optional WGI merge to exercise both paths.
    GhInputMakeOff(g_ghProf);
    g_ghProf.bind[GH_SRC_RS].kind = GH_TGT_MOUSE;
    GhInputApplyEnabled(true);
    physicalWgi = {};
    physicalWgi.LeftThumbstickX = -.75;
    physicalWgi.RightThumbstickX = .5;
    physicalWgi.Buttons = 4;
    GhWgiPadReading reading{};
    for (bool inject : {false,true}) {
        injectWgi = inject;
        mergeCount = 0;
        assert(Hook_WgiPadRead(&selectedPad,&reading) == S_OK);
        assert(reading.RightThumbstickX == 0 && reading.LeftThumbstickX == -.75 && reading.Buttons == 4);
        assert(Hook_WgiPadRead(&secondPad,&reading) == S_OK);
        assert(reading.RightThumbstickX == .5 && reading.LeftThumbstickX == -.75 && reading.Buttons == 4);
        g_wgiHostPoll = true;
        assert(Hook_WgiPadRead(&selectedPad,&reading) == S_OK && reading.RightThumbstickX == .5);
        g_wgiHostPoll = false;
        assert(mergeCount == int(inject));
    }
    GhInputApplyEnabled(false);
    assert(!GhInputFilterMerged());
    assert(Hook_WgiPadRead(&selectedPad,&reading) == S_OK && reading.RightThumbstickX == 1.);
    injectWgi = false;
    g_guestInputReady = false;
    g_title = nullptr;
    std::puts("Mapped camera: filtered reads preserve strafe and raw look, WGI routes each stick once");
}

static void testGeometryMouse(HWND h, int width, int height) {
    GhTitle fixture{322170,"builtin-geometrydash"};
    g_title = &fixture;
    g_winW=width;
    g_winH=height;
    GhInputOnGuestStart(fixture.steamAppId,L".",L"fixture.exe");
    g_guestInputReady = true;
    assert(GhInputGamePointer() && GhInputMouseOnly());
    XINPUT_STATE state{};
    XINPUT_CAPABILITIES caps{};
    assert(Bed_XInputGetState(0,&state)==ERROR_DEVICE_NOT_CONNECTED);
    assert(Bed_XInputGetCapabilities(0,0,&caps)==ERROR_DEVICE_NOT_CONNECTED);
    assert(GhInputNavigationCapture() & XINPUT_GAMEPAD_A);
    assert(GhInputNavigationCapture() & ghguestmenu::LeftStick);
    uint64_t now=1000;
    auto send = [&](WORD buttons, SHORT y=0) {
        g_padState={};
        g_padState.wButtons=buttons;
        g_padState.sThumbLY=y;
        GhInputApplyAt(now+=16);
    };
    auto pump = [&] {
        MSG m{};
        while (Bed_PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            if (m.message==WM_LBUTTONDOWN || m.message==WM_LBUTTONUP || m.message==WM_MOUSEMOVE)
                assert(m.pt.x==SHORT(LOWORD(m.lParam)) && m.pt.y==SHORT(HIWORD(m.lParam)));
            Bed_DispatchMessageW(&m);
        }
    };
    trackPointer=true;
    mouseDowns=mouseUps=0;
    send(XINPUT_GAMEPAD_A); // carried through from the library
    send(0);
    send(0,-32767);
    pump();
    assert(!mouseDowns && !mouseUps);
    POINT at{};
    assert(Bed_GetCursorPos(&at) && at.y>height/2);
    // Emulate a slow frame. Both click edges and later movement arrived
    // before the first poll. The click must keep its original point.
    pointerEvents.clear();
    lastMove={-1,-1};
    send(XINPUT_GAMEPAD_A);
    send(0);
    send(0,-32767);
    assert(Bed_GetAsyncKeyState(VK_LBUTTON)==0);
    pump();
    assert((pointerEvents==std::vector<UINT>{WM_MOUSEMOVE,WM_LBUTTONDOWN,WM_LBUTTONUP,WM_MOUSEMOVE}));
    assert(pressedAt.x==at.x && pressedAt.y==at.y && releasedAt.y==at.y);
    assert(mouseDowns==1 && mouseUps==1);
    POINT after{};
    assert(Bed_GetCursorPos(&after) && after.y>at.y);
    // A long press remains one down edge, including during a drag.
    send(XINPUT_GAMEPAD_A);
    for (int i=0;i<12;++i) send(XINPUT_GAMEPAD_A,32767);
    pump();
    assert(mouseDowns==2 && mouseUps==1 && Bed_GetAsyncKeyState(VK_LBUTTON)<0);
    send(0);
    pump();
    assert(mouseDowns==2 && mouseUps==2 && releasedAt.y<pressedAt.y);
    send(XINPUT_GAMEPAD_X);
    checkKey(h,VK_SPACE,true,false);
    send(0);
    checkKey(h,VK_SPACE,false,false);
    assert(mouseDowns==2 && mouseUps==2);
    assert(GhInputSelectId("builtin-off",false));
    assert(!GhInputMouseOnly());
    send(XINPUT_GAMEPAD_A,12345);
    assert(Bed_XInputGetCapabilities(0,0,&caps)==ERROR_SUCCESS);
    assert(Bed_XInputGetState(0,&state)==ERROR_SUCCESS);
    assert(state.Gamepad.wButtons==XINPUT_GAMEPAD_A && state.Gamepad.sThumbLY==12345);
    send(0);
    pump();
    assert(mouseDowns==2 && mouseUps==2);
    trackPointer=false;
    g_guestInputReady=false;
    g_title=nullptr;
    std::printf("Geometry Dash %dx%d mouse click, delayed pump, drag and native controller handoff passed.\n",width,height);
}

int main() {
    static_assert(sizeof(void*) == 8);
    SetEnvironmentVariableA("GH_WINDOW_CREATION", nullptr);
    WNDCLASSW wc{};
    wc.lpszClassName = L"WindowStartupTest";
    wc.lpfnWndProc = FixtureProc;
    wc.cbWndExtra = sizeof(void*) + sizeof(int);
    assert(Bed_RegisterClassW(&wc));
    HWND h = Bed_CreateWindowExW(0, wc.lpszClassName, L"Test", WS_VISIBLE, 0, 0, 640, 480,
                                 nullptr, nullptr, nullptr, &context);
    assert(h);
    MSG msg{};
    for (unsigned i = 0; i < 16 && Bed_PeekMessageW(&msg, h, 0, 0, PM_REMOVE); ++i)
        Bed_DispatchMessageW(&msg);
    assert(context.focused);
    testGuestMenu(h);
    testRawWidths(h);
    testMappedCameraTransport(h);
    testGeometryMouse(h,480,270);
    testGeometryMouse(h,1920,1080);
    assert(Bed_DestroyWindow(h));
    assert((lifecycle == std::vector<UINT>{WM_NCCREATE, WM_CREATE, WM_SETFOCUS, WM_DESTROY, WM_NCDESTROY}));
    assert(!Bed_GetWindowLongPtrW(h, 0));
    std::puts("x64 main window: creation context reached the first focus and was cleared on destroy");
}
