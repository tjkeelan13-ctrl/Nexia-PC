// Windows x64 regression for a GLFW-style procedure that reads its context on focus.
// Build with toolchain/nexia/test-window-startup.py.
#include <windows.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "gh_injected_messages.h"
#include "gh_test_window_profile.inc"

static const HWND kFakeHwnd = (HWND)(uintptr_t)0x477a01;
static WNDPROC g_guestWndProc = nullptr;
static DWORD g_guestWndTid;
static LONG_PTR g_fakeWndUser, g_fakeWndStyle, g_fakeWndExStyle;
static std::mutex g_kmMutex;
static std::deque<MSG> g_kmQueue;
static int g_kmCurX, g_kmCurY;
static constexpr auto kLocalState = L"";
static bool ReadWholeFile(const std::wstring&, std::vector<uint8_t>&, bool) { return false; }
static void Diag(const std::string&) {}
static std::string Hex(uint64_t) { return {}; }
static void ClickDiagDispatch(const MSG*, const char*) {}
static int GhRawInput() { return 0; }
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
#include "gh_test_window_beds.inc"

struct Context { bool focused; };
static Context context;
static std::vector<UINT> lifecycle;

static LRESULT CALLBACK FixtureProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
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
    assert(Bed_DestroyWindow(h));
    assert((lifecycle == std::vector<UINT>{WM_NCCREATE, WM_CREATE, WM_SETFOCUS, WM_DESTROY, WM_NCDESTROY}));
    assert(!Bed_GetWindowLongPtrW(h, 0));
    std::puts("x64 main window: creation context reached the first focus and was cleared on destroy");
}
