// Windows Store guest-side proof using only symbols from the packaged provider.
#include <windows.h>
#include "nexia_gl_drawable.h"
#include <cstring>

namespace {
constexpr uint32_t width = 37;
constexpr uint32_t height = 19;
constexpr unsigned rendererName = 0x1F01;
constexpr unsigned colorBuffer = 0x4000;
constexpr unsigned scissorTest = 0x0C11;

template<class T> T entry(HMODULE module, const char* name) {
    return reinterpret_cast<T>(GetProcAddress(module, name));
}

struct Target {
    NexiaGlPresent present;
    void* user;
    bool greenCorner = false;
    unsigned verifiedFrames = 0;
};

int NEXIA_GL_CALL inspect(void* user, const unsigned char* bytes, size_t length,
                          uint32_t w, uint32_t h, uint32_t pitch, NexiaGlRowOrigin origin) {
    auto& target = *static_cast<Target*>(user);
    if (!bytes || w != width || h != height || pitch != w * 4 || length != size_t(pitch) * h)
        return 0;
    if (origin != NEXIA_GL_TOP_DOWN && origin != NEXIA_GL_BOTTOM_UP) return 0;

    for (unsigned y = 0; y < h; ++y) {
        const unsigned row = origin == NEXIA_GL_TOP_DOWN ? h - 1 - y : y;
        for (unsigned x = 0; x < w; ++x) {
            const auto* pixel = bytes + row * pitch + 4 * x;
            const bool inCorner = x < 5 && y < 4;
            const unsigned char green = (inCorner == target.greenCorner) ? 255 : 0;
            if (pixel[0] != 0 || pixel[1] != green || pixel[2] != 255 - green || pixel[3] != 255)
                return 0;
        }
    }
    ++target.verifiedFrames;
    return target.present ? target.present(target.user, bytes, length, w, h, pitch, origin) : 1;
}

const char* drawFrames(HMODULE module, void* dc, Target& target) {
    // The Windows Store partition omits the desktop GL function declarations.
    auto getString = entry<const unsigned char* (WINAPI*)(unsigned)>(module, "glGetString");
    auto color = entry<void (WINAPI*)(float,float,float,float)>(module, "glClearColor");
    auto clear = entry<void (WINAPI*)(unsigned)>(module, "glClear");
    auto enable = entry<void (WINAPI*)(unsigned)>(module, "glEnable");
    auto disable = entry<void (WINAPI*)(unsigned)>(module, "glDisable");
    auto scissor = entry<void (WINAPI*)(int,int,int,int)>(module, "glScissor");
    auto proc = entry<FARPROC (WINAPI*)(const char*)>(module, "wglGetProcAddress");
    auto swap = entry<decltype(&NexiaGlSwapBuffers)>(module, "NexiaGlSwapBuffers");
    if (!getString || !color || !clear || !enable || !disable || !scissor || !proc || !swap)
        return "wgl-gl-exports";
    const auto* driver = reinterpret_cast<const char*>(getString(rendererName));
    if (!driver || !std::strstr(driver, "softpipe") || !proc("glCreateShader")) return "wgl-gl-dispatch";

    for (unsigned frame = 0; frame < 2; ++frame) {
        target.greenCorner = frame == 1;
        disable(scissorTest);
        color(0, target.greenCorner ? 0.f : 1.f, target.greenCorner ? 1.f : 0.f, 1);
        clear(colorBuffer);
        scissor(0, 0, 5, 4);
        enable(scissorTest);
        color(0, target.greenCorner ? 1.f : 0.f, target.greenCorner ? 0.f : 1.f, 1);
        clear(colorBuffer);
        if (!swap(dc) || target.verifiedFrames != frame + 1) return "wgl-swap";
    }
    return "passed";
}

const char* exercise(HMODULE module, Target& target) {
    auto add = entry<decltype(&NexiaGlRegisterDrawable)>(module, "NexiaGlRegisterDrawable");
    auto remove = entry<decltype(&NexiaGlUnregisterDrawable)>(module, "NexiaGlUnregisterDrawable");
    auto create = entry<void* (WINAPI*)(void*)>(module, "wglCreateContext");
    auto bind = entry<int (WINAPI*)(void*,void*)>(module, "wglMakeCurrent");
    auto drop = entry<int (WINAPI*)(void*)>(module, "wglDeleteContext");
    if (!add || !remove || !create || !bind || !drop) return "wgl-exports";

    void* dc = &target;
    if (!add(dc, width, height, inspect, &target)) return "wgl-register-dc";
    void* context = create(dc);
    const char* status = "wgl-create-context";
    if (context) {
        status = "wgl-make-current";
        if (bind(dc, context)) {
            status = drawFrames(module, dc, target);
            if (!bind(nullptr, nullptr)) status = "wgl-unbind";
        }
        if (!drop(context)) status = "wgl-delete-context";
    }
    if (!remove(dc)) status = "wgl-release-dc";
    return status;
}
}

const char* storeWglFrame(NexiaGlPresent present, void* user) {
    HMODULE module = LoadPackagedLibrary(L"opengl32.dll", 0);
    if (!module) return "wgl-package-load";
    Target target{present, user};
    const char* status = exercise(module, target);
    FreeLibrary(module);
    return status;
}
