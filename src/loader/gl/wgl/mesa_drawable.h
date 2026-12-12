// A window's GDI contract when the host has selected the Mesa presenter.
// The host owns the HWND, unique DC token, and presenter until detach succeeds.
#pragma once
#include <windows.h>
#include <limits>
#include <mutex>
#include "../provider/nexia_gl_drawable.h"

namespace nexiagl {
struct DrawableApi {
    decltype(&NexiaGlRegisterDrawable) registerDc;
    decltype(&NexiaGlUnregisterDrawable) unregisterDc;
    decltype(&NexiaGlSwapBuffers) swap;
};

class MesaDrawable {
    std::mutex mutex;
    HWND window = nullptr;
    HDC dc = nullptr;
    unsigned width = 0, height = 0, leases = 0;
    bool selected = false, freshLease = false;
    NexiaGlPresent present = nullptr;
    void* target = nullptr;
    DrawableApi api{};

    bool owns(HDC candidate) const { return leases && dc && candidate == dc; }

public:
    bool attach(HWND owner, HDC token, unsigned w, unsigned h, DrawableApi functions,
                NexiaGlPresent presenter, void* user) {
        std::lock_guard<std::mutex> lock(mutex);
        if (window || !owner || !token || !w || !h || uint64_t(w) * h > 16u * 1024 * 1024 ||
            !presenter || !functions.registerDc || !functions.unregisterDc || !functions.swap) return false;
        window = owner; dc = token; width = w; height = h;
        api = functions; present = presenter; target = user;
        return true;
    }

    HDC acquire(HWND owner) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!window || owner != window || leases == (std::numeric_limits<unsigned>::max)()) return nullptr;
        if (!leases) freshLease = true;
        ++leases;
        return dc;
    }

    int release(HWND owner, HDC token) {
        std::lock_guard<std::mutex> lock(mutex);
        if (owner != window || !owns(token)) return 0;
        --leases;
        return 1;
    }

    static PIXELFORMATDESCRIPTOR format() {
        PIXELFORMATDESCRIPTOR p{};
        p.nSize = sizeof(p);
        p.nVersion = 1;
        // Mesa supplies the implementation. This is neither the Windows GDI
        // generic renderer nor its accelerated variant. No acceleration extension is advertised.
        p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        p.iPixelType = PFD_TYPE_RGBA;
        p.cColorBits = 24; p.cAlphaBits = 8;
        p.cRedBits = p.cGreenBits = p.cBlueBits = 8;
        p.cGreenShift = 8; p.cBlueShift = 16; p.cAlphaShift = 24;
        p.cDepthBits = 24; p.cStencilBits = 8;
        p.iLayerType = PFD_MAIN_PLANE;
        return p;
    }

    int describe(HDC token, int index, UINT bytes, PIXELFORMATDESCRIPTOR* out) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!owns(token)) return 0;
        if (!out) return 1; // Number of formats for this drawable.
        if (index != 1 || bytes < sizeof(*out)) return 0;
        *out = format();
        return 1;
    }

    int choose(HDC token, const PIXELFORMATDESCRIPTOR* wanted) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!owns(token) || !wanted || wanted->nSize != sizeof(*wanted) || wanted->nVersion != 1 ||
            wanted->iPixelType != PFD_TYPE_RGBA || wanted->iLayerType != PFD_MAIN_PLANE ||
            (wanted->dwFlags & (PFD_STEREO | PFD_DRAW_TO_BITMAP | PFD_SUPPORT_GDI))) return 0;
        return 1;
    }

    int get(HDC token) {
        std::lock_guard<std::mutex> lock(mutex);
        return owns(token) && selected ? 1 : 0;
    }

    BOOL set(HDC token, int index) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!owns(token) || index != 1) return FALSE;
        // A temporary WGL probe can release its DC and then create the actual
        // game window. Both windows use the launcher's one HWND. Acknowledge
        // the same immutable format on a new lease without registering twice.
        if (selected) {
            if (!freshLease) return FALSE;
            freshLease = false;
            return TRUE;
        }
        if (!api.registerDc(dc, width, height, present, target)) return FALSE;
        freshLease = false;
        selected = true;
        return TRUE;
    }

    BOOL swap(HDC token) {
        decltype(api.swap) run;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!owns(token) || !selected) return FALSE;
            run = api.swap;
        }
        // A present can reenter window code. Provider owns the in-flight binding.
        return run(token) ? TRUE : FALSE;
    }

    bool detach() {
        std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
        if (!lock || !window || leases || (selected && !api.unregisterDc(dc))) return false;
        window = nullptr; dc = nullptr; selected = false;
        api = {}; present = nullptr; target = nullptr;
        return true;
    }
};
}
