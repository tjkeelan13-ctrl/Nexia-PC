// Exercise the guest keyboard dispatch with WM and raw queue recorders.
#include <cassert>
#include <cstdint>
#include <mutex>
#include <vector>

using LPARAM = int64_t;
using USHORT = uint16_t;
constexpr int VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12;
constexpr int VK_LSHIFT = 0xa0, VK_RSHIFT = 0xa1, VK_LCONTROL = 0xa2, VK_RCONTROL = 0xa3;
constexpr int VK_LMENU = 0xa4, VK_RMENU = 0xa5;
constexpr int WM_KEYDOWN = 0x100, WM_KEYUP = 0x101;

static bool g_vkDown[256]{}, g_kmActive{};
static std::mutex g_kmMutex;
static unsigned rawMode = 4;
static unsigned GhRawInput() { return rawMode; }
struct Message { int kind, key; LPARAM lp; };
struct Packet { int key, scan; bool down, extended; };
static std::vector<Message> messages;
static std::vector<Packet> packets;
static void KM_Push(int kind, int key, LPARAM lp) { messages.push_back({kind, key, lp}); }
static void PushRawKeyboard(int key, int scan, bool down, bool extended)
{
    packets.push_back({key, scan, down, extended});
}
#include "gh_keyboard_delivery.h"

constexpr auto keyboard = GhKeySource::Keyboard;
constexpr auto controller = GhKeySource::Controller;
constexpr LPARAM previous = 1LL << 30, released = previous | (1LL << 31), extended = 1LL << 24;
static void overlap(int vk, int scan, bool ext)
{
    const LPARAM make = 1 | (LPARAM(scan) << 16) | (ext ? extended : 0);
    const LPARAM repeat = (make + 3) | previous;
    for (auto first : {keyboard, controller}) {
        auto second = first == keyboard ? controller : keyboard;
        for (auto releaseFirst : {first, second}) {
            auto releaseLast = releaseFirst == keyboard ? controller : keyboard;
            messages.clear();
            packets.clear();
            KM_DeliverKey(first, vk, true, make);
            KM_DeliverKey(second, vk, true, make);
            KM_DeliverKey(controller, vk, true, make); // unchanged controller poll
            assert(messages.size() == 1 && packets.size() == 1 && g_vkDown[vk]);
            KM_DeliverKey(keyboard, vk, true, repeat);
            assert(messages.size() == 2 && messages.back().kind == WM_KEYDOWN && messages.back().lp == repeat);
            KM_DeliverKey(releaseFirst, vk, false, make | released);
            assert(g_vkDown[vk] && messages.size() == 2 && packets.size() == 2);
            KM_DeliverKey(releaseLast, vk, false, make | released);
            assert(!g_vkDown[vk] && !g_synVk[vk] && messages.size() == 3 && packets.size() == 3);
            assert(messages.front().kind == WM_KEYDOWN && messages.front().lp == make);
            assert(messages.back().kind == WM_KEYUP && messages.back().lp == (make | released));
            for (size_t i = 0; i < packets.size(); ++i) {
                assert(messages[i].key == vk && packets[i].key == vk && packets[i].scan == scan);
                assert(packets[i].down == (i < 2) && packets[i].extended == ext);
            }
        }
    }
}
int main()
{
    overlap(VK_CONTROL, 0x1d, false);
    overlap(VK_SHIFT, 0x2a, false);
    overlap(0x0d, 0x1c, false); // Enter
    overlap(0x26, 0x48, true); // Up arrow
    messages.clear();
    packets.clear();
    const LPARAM leftShift = (0x2a << 16) | 1, rightShift = (0x36 << 16) | 1;
    KM_DeliverKey(keyboard, VK_LSHIFT, true, leftShift);
    KM_DeliverKey(controller, VK_SHIFT, true, leftShift);
    KM_DeliverKey(controller, VK_LSHIFT, true, leftShift);
    KM_DeliverKey(keyboard, VK_SHIFT, true, rightShift);
    assert(g_vkDown[VK_SHIFT] && g_vkDown[VK_LSHIFT] && g_vkDown[VK_RSHIFT] && messages.size() == 2);
    KM_DeliverKey(keyboard, VK_LSHIFT, false, leftShift | released);
    KM_DeliverKey(controller, VK_LSHIFT, false, leftShift | released);
    assert(g_vkDown[VK_LSHIFT] && messages.size() == 2);
    KM_DeliverKey(controller, VK_SHIFT, false, leftShift | released);
    assert(!g_vkDown[VK_LSHIFT] && g_vkDown[VK_SHIFT] && messages.back().key == VK_LSHIFT);
    KM_DeliverKey(keyboard, VK_SHIFT, false, rightShift | released);
    assert(!g_vkDown[VK_SHIFT] && messages.size() == 4 && packets.size() == 4);

    rawMode = 0;
    KM_DeliverKey(keyboard, 0x0d, true, 0x1c0001);
    KM_DeliverKey(keyboard, 0x0d, false, 0x1c0001 | released);
    assert(g_kmActive && messages.size() == 6 && packets.size() == 4);
}
