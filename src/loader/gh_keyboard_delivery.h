// CoreWindow and the pad remapper feed the same emulated guest keyboard.
#pragma once

#include <atomic>
#include <mutex>

enum class GhKeySource { Keyboard, Controller };
static std::atomic<bool> g_synVk[256]{}; // indexed by the original binding VK

// Serialize producers through publication of both the WM and raw edges. KM_Push
// takes g_kmMutex itself, so only hold that mutex while updating the polled view.
static void KM_DeliverKey(GhKeySource source, int vk, bool down, LPARAM lp)
{
    static std::mutex deliveryMutex;
    static bool physical[256]{};
    static int messageKey[256]{};
    std::lock_guard<std::mutex> dispatch(deliveryMutex);

    const auto scan = static_cast<USHORT>((lp >> 16) & 0xff);
    const bool extended = (lp & ((LPARAM)1 << 24)) != 0;
    int lane = vk;
    if (vk == VK_SHIFT) lane = scan == 0x36 ? VK_RSHIFT : VK_LSHIFT;
    if (vk == VK_CONTROL) lane = extended ? VK_RCONTROL : VK_LCONTROL;
    if (vk == VK_MENU) lane = extended ? VK_RMENU : VK_LMENU;

    // The left/right modifier VKs are three contiguous pairs. A generic
    // controller binding emits the left scan, just like MapVirtualKey.
    const int generic = (lane >= VK_LSHIFT && lane <= VK_RMENU)
                      ? VK_SHIFT + (lane - VK_LSHIFT) / 2 : 0;
    const bool left = generic && (lane - VK_LSHIFT) % 2 == 0;
    const auto held = [&] {
        return physical[lane] || g_synVk[lane].load(std::memory_order_relaxed) ||
               (left && g_synVk[generic].load(std::memory_order_relaxed));
    };
    const bool wasHeld = held();
    const bool keyboard = source == GhKeySource::Keyboard;
    const bool wasPhysical = physical[lane];
    if (keyboard) physical[lane] = down;
    else g_synVk[vk].store(down, std::memory_order_relaxed);
    const bool isHeld = held();
    {
        std::lock_guard<std::mutex> state(g_kmMutex);
        g_vkDown[lane] = isHeld;
        if (generic) {
            const int leftKey = VK_LSHIFT + 2 * (generic - VK_SHIFT);
            g_vkDown[generic] = g_vkDown[leftKey] || g_vkDown[leftKey + 1];
        }
        if (keyboard || down) g_kmActive = true;
    }

    // An OS repeat carries its own repeat count, previous-state flag and scan.
    // Forward a physical-only orphan break as before (e.g. a focus change).
    const bool repeat = keyboard && down && (wasPhysical || ((lp >> 30) & 1));
    const bool orphanBreak = keyboard && !down && !wasHeld;
    if (wasHeld == isHeld && !repeat && !orphanBreak) return;
    if (!wasHeld) messageKey[lane] = vk;
    const auto key = static_cast<USHORT>(messageKey[lane]);
    KM_Push(down ? WM_KEYDOWN : WM_KEYUP, key, lp);
    if (GhRawInput() & 4) PushRawKeyboard(key, scan, down, extended);
}
