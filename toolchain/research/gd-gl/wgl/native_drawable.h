#pragma once
#include <windows.h>

// The rendering provider supplies a real backing window for this guest window.
// This object is owned by a single render thread, one per window. The lifetime
// of the backing window must cover the DC lease. Ordinary GDI font and screen
// DCs have no window surface and must never be registered as backing windows.
class NativeDrawable {
    HWND guest_{};
    HWND backing_{};
    HDC dc_{};

public:
    NativeDrawable() = default;
    NativeDrawable(const NativeDrawable&) = delete;
    NativeDrawable& operator=(const NativeDrawable&) = delete;
    ~NativeDrawable() { if (dc_) ReleaseDC(backing_, dc_); }

    HDC acquire(HWND guest, HWND backing) {
        if (dc_ || !guest || !backing || !IsWindow(backing)) return nullptr;
        HDC dc = GetDC(backing);
        if (!dc) return nullptr;
        guest_ = guest;
        backing_ = backing;
        dc_ = dc;
        return dc_;
    }

    bool owns(HDC dc) const { return dc && dc == dc_; }

    int describe(HDC dc, int format, UINT bytes, PIXELFORMATDESCRIPTOR* out) const {
        if (!owns(dc)) return 0;
        return DescribePixelFormat(dc_, format, bytes, out);
    }

    BOOL select(HDC dc, int format, const PIXELFORMATDESCRIPTOR* descriptor) const {
        return owns(dc) && SetPixelFormat(dc_, format, descriptor);
    }

    BOOL present(HDC dc) const { return owns(dc) && SwapBuffers(dc_); }

    int release(HWND guest, HDC dc) {
        if (guest != guest_ || !owns(dc)) return 0;
        const int result = ReleaseDC(backing_, dc_);
        dc_ = nullptr;
        backing_ = nullptr;
        guest_ = nullptr;
        return result;
    }
};
