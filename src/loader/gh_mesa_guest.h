// One optional WGL drawable for the launcher's synthetic main window.
// Registration is private to the selected guest. Never resolve the provider
// from a downloaded game directory or let a retired swap target a new session.
#pragma once
#include <atomic>
#include <string>
#include "gl/wgl/mesa_drawable.h"

namespace nexiagl {
class Guest {
    using Notify = void (WINAPI*)(HDC);
    using Select = void (WINAPI*)(HMODULE, Notify);
    Select select = nullptr;
    using Activity = unsigned (WINAPI*)();
    Activity activity = nullptr;
    std::atomic<HDC> active{};
    bool retired = false;
    uintptr_t serial = 0;
    // Loaded once and retained. The OS may still have forwarded imports or
    // detached workers referring to either DLL when a session finishes.
    HMODULE mesa = nullptr, wgl = nullptr;
    static bool matches(HMODULE dll, const std::wstring& path) {
        wchar_t loaded[1024]{};
        const auto n = dll ? GetModuleFileNameW(dll, loaded, 1024) : 0;
        return n && n < 1024 && _wcsicmp(loaded, path.c_str()) == 0;
    }
    static bool load(HMODULE& dll, const std::wstring& path) {
        if (!dll) dll = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        return matches(dll, path);
    }
public:
    MesaDrawable surface;
    unsigned takeSpriteFlags() const { return activity ? activity() & 3u : 0u; }
    bool enabled() const { return active.load() != nullptr; }
    bool owns(HDC dc) const { return dc && active.load() == dc; }
    HDC acquire(HWND window) { return enabled() ? surface.acquire(window) : nullptr; }

    // Called only by the launcher at a session boundary.
    bool start(const std::wstring& directory, HMODULE proxy, HWND window, UINT width, UINT height,
               NexiaGlPresent present, Notify notify) {
        if (enabled() || retired || directory.empty() || width > 4096 || height > 4096 ||
            !matches(proxy, directory + L"opengl32.dll")) return false;
        select = reinterpret_cast<Select>(GetProcAddress(proxy, "NexiaSelectGlProvider"));
        if (!select || !load(mesa, directory + L"osmesa.dll") ||
            !load(wgl, directory + L"nexiagl.dll")) return false;
        activity = reinterpret_cast<Activity>(GetProcAddress(mesa,"NexiaTakeSpriteFlags"));
        takeSpriteFlags();
        const DrawableApi api{
            reinterpret_cast<decltype(&NexiaGlRegisterDrawable)>(GetProcAddress(wgl, "NexiaGlRegisterDrawable")),
            reinterpret_cast<decltype(&NexiaGlUnregisterDrawable)>(GetProcAddress(wgl, "NexiaGlUnregisterDrawable")),
            reinterpret_cast<decltype(&NexiaGlSwapBuffers)>(GetProcAddress(wgl, "NexiaGlSwapBuffers"))};
        // Opaque cookie, never passed to host GDI.
        const auto dc = reinterpret_cast<HDC>(0x4e58000000000000ull | ++serial);
        if (!surface.attach(window, dc, width, height, api, present, dc)) return false;
        select(wgl, notify);
        active.store(dc);
        return true;
    }
    bool stop() {
        if (!active.exchange(nullptr)) return true;
        select(nullptr, nullptr);
        // A failed detach leaves the old surface quarantined until app exit.
        retired = !surface.detach();
        return !retired;
    }
};
}
