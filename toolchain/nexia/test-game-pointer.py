#!/usr/bin/env python3
"""Exercise launcher mouse messages and cursor-only GL submits with a fake swapchain."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
loader = (root / "src/loader/guest_loader.cpp").read_text()
assert "GhRefreshGamePointer(sessionStart)" in loader


def function(start):
    begin = loader.index(start)
    return loader[begin:loader.index("\n}", begin) + 2] + "\n"


source = r"""
#define GH_LAUNCHER
#include "gh_cursor_ring.h"
#include "gh_pro_controls.h"
#include <atomic>
#include <cassert>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
using LONG=int;
using UINT=unsigned;
using WORD=unsigned short;
using SHORT=short;
using WPARAM=unsigned;
using LPARAM=unsigned;
using HRESULT=int;
constexpr int S_OK=0, DXGI_PRESENT_DO_NOT_WAIT=8;
constexpr int VK_LBUTTON=1,VK_RBUTTON=2,VK_MBUTTON=4,MK_LBUTTON=1,MK_RBUTTON=2,MK_MBUTTON=16;
enum { WM_MOUSEMOVE,WM_LBUTTONDOWN,WM_LBUTTONUP,WM_RBUTTONDOWN,WM_RBUTTONUP,WM_MBUTTONDOWN,WM_MBUTTONUP,WM_MOUSEWHEEL };
static unsigned MAKELPARAM(WORD a,WORD b) { return (unsigned(b)<<16)|a; }
static unsigned MAKEWPARAM(WORD a,WORD b) { return MAKELPARAM(a,b); }
static uint64_t nowMs=1100, g_presentDoneTick=0;
static uint64_t GetTickCount64() {return nowMs;}
static uint64_t InterlockedCompareExchange64(uint64_t* tick,int,int) {return *tick;}
static std::atomic<bool> g_guestInputReady{true},g_guestUserQuit{false},g_kmPadPointer{true},g_guestCursorNull{true};
static std::atomic<int> g_guestCursorCount{-1};
static bool g_guestRunning=true,g_guestSessionLive=true,g_overlayOpen=false,g_kmActive=true,pointer=true;
static int g_kmCurX=240,g_kmCurY=135,g_kmPrevButtons=0,g_kmNetEvents=0;
static bool g_vkDown[8]{};
static std::mutex g_kmMutex,g_d11Mutex;
static std::timed_mutex g_swapDance;
static unsigned g_winW=480,g_winH=270;
static bool GhInputGamePointer() {return pointer;}
static bool GhGuestForcedPointer() {return pointer;}
struct Message { int type; WPARAM buttons; LPARAM position; };
static std::vector<Message> messages;
static void KM_Push(int msg,WPARAM flags,LPARAM xy) {messages.push_back({msg,flags,xy});}
static void PushRawFromButtons(int,int,short,short,short) {}
static struct {bool enabled() const {return true;}} g_glGuest;
struct D3D11_BOX { unsigned left,top,front,right,bottom,back; };
struct ID3D11Resource { bool clean=true; };
static int overlay=0, copies=0, runs=0, presents=0, back=0, status=0;
static int xMargin=0, yMargin=0;
static bool acquired=true,flushed=false;
static void OverlayBlit(ID3D11Resource* dst) {assert(dst->clean); ++overlay;}
struct Device {
    void CopyResource(ID3D11Resource* dst, ID3D11Resource* src) {
        assert(acquired && src->clean && dst!=src);
        dst->clean=true; ++copies;
    }
    void CopySubresourceRegion(ID3D11Resource* dst,int,unsigned x,unsigned y,int,ID3D11Resource*,int,D3D11_BOX* box) {
        assert(acquired && x+box->right-box->left<=1920u+2*xMargin && y+box->bottom-box->top<=1080u+2*yMargin);
        assert(int(x)-int(box->left)==xMargin+4*g_kmCurX-ghcursor::Radius);
        assert(int(y)-int(box->top)==yMargin+4*g_kmCurY-ghcursor::Radius);
        ++runs; dst->clean=false;
    }
    void ReleaseWrappedResources(ID3D11Resource** dst,int) {assert(acquired && !(*dst)->clean); acquired=false;}
    void Flush() {assert(!acquired); flushed=true;}
    HRESULT Present(int sync,int flags) {
        assert(flushed && !sync && flags==DXGI_PRESENT_DO_NOT_WAIT);
        ++presents;
        if (status==S_OK) back^=1;
        return status;
    }
    int GetCurrentBackBufferIndex() {return back;}
    void AcquireWrappedResources(ID3D11Resource**,int) {assert(!acquired); acquired=true; flushed=false;}
} device;
static struct {
    bool ready=true,guestRTSrv=false,guest12=false,scQueue=false,blitStandingReleased=false;
    int rtW=1920,rtH=1080,cur=0;
    Device *swap=&device,*d11ctx=&device,*on12=&device;
    std::unique_ptr<ID3D11Resource> wrapped[2],guestRT,cursorRing;
} g_gfx;
"""
source += function("static void ApplyMouseSample(unsigned")
source += function("static LONG g_lastPointerX")
source += function("static void DrawCursorOverlay(ID3D11Resource* dst)\n{")
source += function("static void GhRefreshGamePointer(")
source += r"""
static void refresh() { GhRefreshGamePointer(1000); }
int main() {
    for (auto& buffer : g_gfx.wrapped) buffer=std::make_unique<ID3D11Resource>();
    g_gfx.guestRT=std::make_unique<ID3D11Resource>();
    g_gfx.cursorRing=std::make_unique<ID3D11Resource>();
    pointer=false;
    DrawCursorOverlay(g_gfx.wrapped[0].get()); assert(!runs);
    pointer=true;
    DrawCursorOverlay(g_gfx.wrapped[0].get()); assert(runs==ghcursor::Mask.count);
    ApplyMouseSample(0,0,70,0);
    assert(messages.size()==1 && messages[0].type==WM_MOUSEMOVE);
    refresh(); // no completed game frame
    g_presentDoneTick=990; refresh(); // stale previous session
    g_presentDoneTick=1090; refresh(); // high guest FPS
    g_presentDoneTick=1010;
    g_overlayOpen=true; refresh(); g_overlayOpen=false;
    pointer=false; refresh(); pointer=true;
    g_gfx.scQueue=true; refresh(); g_gfx.scQueue=false;
    { std::lock_guard lock(g_d11Mutex); std::thread(refresh).join(); }
    { std::lock_guard lock(g_swapDance); std::thread(refresh).join(); }
    assert(!presents && !copies);
    refresh(); assert(presents==1 && g_gfx.cur==1 && overlay==1 && acquired);
    nowMs+=20; refresh(); assert(presents==1); // unchanged position
    ApplyMouseSample(1,0,0,0); ApplyMouseSample(1,0,0,0); assert(g_vkDown[VK_LBUTTON]);
    ApplyMouseSample(0,0,0,0); assert(!g_vkDown[VK_LBUTTON]);
    assert(messages.size()==4 && messages[1].type==WM_MOUSEMOVE && !messages[1].buttons);
    assert(messages[1].position==MAKELPARAM(240,205));
    assert(messages[2].type==WM_LBUTTONDOWN && messages[2].buttons==MK_LBUTTON);
    assert(messages[3].type==WM_LBUTTONUP && messages[3].position==MAKELPARAM(240,205));
    ApplyMouseSample(0,999,999,0);
    assert(messages.back().position==MAKELPARAM(479,269));
    status=-1; refresh();
    assert(acquired && g_gfx.cur==1 && presents==2 && g_lastPointerY==205);
    status=0; refresh(); assert(presents==2); // throttle even a failed submit
    nowMs+=20; refresh();
    assert(acquired && g_gfx.cur==0 && presents==3 && g_lastPointerY==269);
    assert(copies==3 && overlay==3 && g_gfx.guestRT->clean && g_presentDoneTick==1010);
    xMargin=80; g_gfx.rtW=2080;
    DrawCursorOverlay(g_gfx.wrapped[0].get());
    xMargin=0; g_gfx.rtW=1920; yMargin=60; g_gfx.rtH=1200;
    DrawCursorOverlay(g_gfx.wrapped[0].get());
}
"""
with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / "pointer"
    subprocess.run(["g++", "-std=c++20", "-I", str(root / "src/loader"), "-pthread",
                    "-Wall", "-Wextra", "-Werror", "-x", "c++", "-", "-o", str(binary)],
                   input=source, text=True, check=True)
    subprocess.run([binary], timeout=5, check=True)
print("Controller cursor scaling, mouse edges, slow GL refresh and busy swapchain passed")
