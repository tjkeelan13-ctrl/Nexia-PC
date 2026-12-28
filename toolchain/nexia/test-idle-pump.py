#!/usr/bin/env python3
"""Exercise the production message waits with a deterministic USER32 clock and queue."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


root = Path(__file__).resolve().parents[2]
loader = (root / "src/loader/guest_loader.cpp").read_text(encoding="utf-8")


def section(begin, end):
    start = loader.index(begin)
    return loader[start:loader.index(end, start)]


for entry in ("GetMessageA", "GetMessageW", "WaitMessage"):
    assert loader.count(f"(void*)&Bed_{entry}" + "}") == 2, entry

harness = r"""
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#define WINAPI
#define RECON_COUNT(tag) ((void)0)
using BOOL = int;
using LONG = long;
using DWORD = uint32_t;
using ULONGLONG = uint64_t;
using UINT = unsigned;
using HANDLE = void*;
using HWND = void*;
constexpr BOOL TRUE=1, FALSE=0;
constexpr DWORD INFINITE=0xffffffffu, WAIT_TIMEOUT=258, WAIT_IO_COMPLETION=192, WAIT_OBJECT_0=0;
constexpr DWORD MWMO_WAITALL=1, MWMO_ALERTABLE=2;
constexpr UINT WM_NULL=0, WM_QUIT=18, WM_KEYDOWN=256, WM_MOUSEMOVE=512;
constexpr UINT PM_NOREMOVE=0, PM_REMOVE=1;
struct MSG {
    HWND hwnd{};
    UINT message{};
    uintptr_t wParam{},lParam{};
    DWORD time{};
    struct { int x,y; } pt{};
};
using LPMSG=MSG*;
static int window, other;
static HWND kFakeHwnd=&window;
static std::atomic<bool> g_guestIdlePump{false};
static bool g_guestWndProc=true, t_cefWin=false, cefCaller=false;
static DWORD g_guestWndTid=42, tid=42;
static ULONGLONG now=0, deliverAt=0;
static std::deque<MSG> queue;
static bool alert=false;
static int handleWaits=0, nativeWaits=0, nativeGets=0;
static DWORD GetCurrentThreadId() { return tid; }
static ULONGLONG GetTickCount64() { return now; }
static DWORD GetTickCount() { return DWORD(now); }
static unsigned GhRawInput() { return 0; }
static void* _ReturnAddress() { return nullptr; }
static bool GhCefWinCaller(void*) { return cefCaller; }
static LONG InterlockedIncrement(volatile LONG* n) { const LONG v=*n+1; *n=v; return v; }
static void Diag(const std::string&) {}
static std::string Hex(DWORD v) { return std::to_string(v); }
static DWORD SleepEx(DWORD ms, BOOL alertable) {
    assert(ms && ms <= 2);
    if (alert && alertable) return WAIT_IO_COMPLETION;
    now+=ms;
    if (deliverAt && now >= deliverAt) {
        queue.push_back({kFakeHwnd, WM_KEYDOWN});
        deliverAt=0;
    }
    return 0;
}
static void Sleep(DWORD ms) { SleepEx(ms,FALSE); }
static DWORD WaitForMultipleObjectsEx(DWORD n, const HANDLE* hs, BOOL all, DWORD ms, BOOL alertable) {
    assert(n==2 && hs && all && ms==10 && alertable);
    ++handleWaits;
    return WAIT_OBJECT_0;
}
static BOOL NativeGet(LPMSG, HWND, UINT, UINT) { ++nativeGets; return 7; }
static BOOL NativeWait() { ++nativeWaits; return 8; }
static void* GetModuleHandleW(const wchar_t*) { return nullptr; }
static void* GetProcAddress(void*,const char* symbol) {
    return !strcmp(symbol,"GetMessageA") ? (void*)&NativeGet : (void*)&NativeWait;
}
namespace ghwnd2 {
static bool Peek(LPMSG, HWND, UINT, UINT, UINT, bool*) { return false; }
}
static bool FillInjectedMsg(LPMSG m, HWND h, UINT lo, UINT hi, UINT flags=PM_REMOVE) {
    for (auto it=queue.begin(); it!=queue.end(); ++it) {
        if ((h && h!=it->hwnd) ||
            ((lo||hi) && (it->message<lo || it->message>hi))) continue;
        *m=*it;
        if (flags & PM_REMOVE) queue.erase(it);
        return true;
    }
    return false;
}
"""
harness += section("static bool GhIdleMainPump(", "static BOOL   WINAPI Bed_TranslateMessage(")
harness += section("static bool GhMsgPendingForThisThread(", "// A no-op except on a thread")
harness += r"""
int main() {
    MSG m{};
    assert(Bed_GetMessageA(&m,nullptr,0,0)==7 && Bed_WaitMessage()==8);
    assert(!Bed_GetMessageW(&m,nullptr,0,0) && m.message==WM_QUIT);
    g_guestIdlePump=true;
    for (auto fn : {Bed_GetMessageA,Bed_GetMessageW}) {
        const auto start=now;
        for (int i=0;i<300;++i) {
            m={&other,WM_MOUSEMOVE,99,42};
            assert(fn(&m,kFakeHwnd,0,0)==TRUE);
            assert(m.hwnd==kFakeHwnd && m.message==WM_NULL && !m.wParam && !m.lParam);
        }
        assert(now-start==4800 && queue.empty());
        queue.push_back({kFakeHwnd,WM_MOUSEMOVE});
        deliverAt=now+6;
        assert(fn(&m,nullptr,WM_KEYDOWN,WM_KEYDOWN) && m.message==WM_KEYDOWN);
        assert(now-start==4806 && queue.size()==1);
        assert(Bed_WaitMessage() && queue.size()==1 && now-start==4806);
        assert(fn(&m,nullptr,0,0) && m.message==WM_MOUSEMOVE && queue.empty());
        queue.push_back({kFakeHwnd,WM_QUIT});
        assert(!fn(&m,nullptr,0,0) && m.message==WM_QUIT);
    }
    auto start=now;
    assert(Bed_WaitMessage() && now-start==16);
    assert(Bed_MsgWaitForMultipleObjects(0,nullptr,FALSE,0,0)==WAIT_TIMEOUT && now-start==16);
    assert(Bed_MsgWaitForMultipleObjects(0,nullptr,FALSE,5,0)==WAIT_TIMEOUT && now-start==21);
    alert=true;
    assert(Bed_MsgWaitForMultipleObjectsEx(0,nullptr,INFINITE,0,MWMO_ALERTABLE)==WAIT_IO_COMPLETION);
    alert=false;
    deliverAt=now+4;
    assert(Bed_MsgWaitForMultipleObjectsEx(0,nullptr,INFINITE,0,0)==WAIT_OBJECT_0);
    assert(now-start==25 && queue.size()==1);
    // An auxiliary window, CEF or worker thread must never consume the main queue.
    assert(Bed_GetMessageA(&m,&other,0,0)==7);
    tid=44;
    assert(Bed_GetMessageA(&m,nullptr,0,0)==7 && Bed_WaitMessage()==8);
    tid=g_guestWndTid;
    t_cefWin=true;
    assert(Bed_GetMessageA(&m,nullptr,0,0)==7 && Bed_WaitMessage()==8);
    t_cefWin=false;
    cefCaller=true;
    assert(Bed_GetMessageA(&m,nullptr,0,0)==7);
    cefCaller=false;
    assert(queue.size()==1 && nativeGets==5 && nativeWaits==3);
    assert(Bed_GetMessageW(&m,nullptr,0,0) && m.message==WM_KEYDOWN && queue.empty());
    HANDLE objects[]{&window,&other};
    assert(Bed_MsgWaitForMultipleObjectsEx(2,objects,INFINITE,0,MWMO_WAITALL|MWMO_ALERTABLE)==WAIT_OBJECT_0);
    assert(handleWaits==1 && now-start==25);
}
"""
with TemporaryDirectory() as directory:
    source = Path(directory) / "idle.cpp"
    binary = Path(directory) / "idle"
    source.write_text(harness, encoding="utf-8")
    subprocess.run(["g++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror",
                    source, "-o", binary], check=True)
    subprocess.run([binary], check=True, timeout=10)
print("Idle pump, filtered wake, native owner isolation and real handle waits passed")
