// Windows Store guest-side proof. Never load desktop system GL or a game binary.
#include <windows.h>
#include "nexia_gl_drawable.h"
#include <cstring>

namespace {
template<class T> T entry(HMODULE m,const char* name) {
    return reinterpret_cast<T>(GetProcAddress(m,name));
}

struct Target {
    NexiaGlPresent present;
    void* user;
    bool matched = false;
};

int NEXIA_GL_CALL inspect(void* user, const unsigned char* bytes, size_t length,
                          uint32_t w, uint32_t h, uint32_t pitch, NexiaGlRowOrigin origin) {
    auto& target = *static_cast<Target*>(user);
    if (!bytes || w != 37 || h != 19 || pitch != w*4 || length != size_t(pitch)*h) return 0;
    for (unsigned y=0; y<h; ++y) {
        const unsigned row = origin == NEXIA_GL_TOP_DOWN ? h-1-y : y;
        for (unsigned x=0; x<w; ++x) {
            const auto* p = bytes + row*pitch + 4*x;
            bool green = x<5 && y<4;
            if (p[0] || p[1]!=(green?255:0) || p[2]!=(green?0:255) || p[3]!=255) return 0;
        }
    }
    target.matched = true;
    return target.present ? target.present(target.user,bytes,length,w,h,pitch,origin) : 1;
}
}

const char* storeWglFrame(NexiaGlPresent present, void* user) {
    HMODULE module = LoadPackagedLibrary(L"opengl32.dll", 0);
    if (!module) return "wgl-package-load";
    auto add = entry<decltype(&NexiaGlRegisterDrawable)>(module,"NexiaGlRegisterDrawable");
    auto remove = entry<decltype(&NexiaGlUnregisterDrawable)>(module,"NexiaGlUnregisterDrawable");
    auto swap = entry<decltype(&NexiaGlSwapBuffers)>(module,"NexiaGlSwapBuffers");
    auto create = entry<void* (WINAPI*)(void*)>(module,"wglCreateContext");
    auto bind = entry<int (WINAPI*)(void*,void*)>(module,"wglMakeCurrent");
    auto drop = entry<int (WINAPI*)(void*)>(module,"wglDeleteContext");
    auto proc = entry<FARPROC (WINAPI*)(const char*)>(module,"wglGetProcAddress");
    const char* result = "wgl-exports";
    if (add && remove && swap && create && bind && drop && proc) {
        Target target{present,user};
        void* dc = &target;
        bool registered = add(dc,37,19,inspect,&target) != 0;
        void* rc = registered ? create(dc) : nullptr;
        result = "wgl-make-current";
        if (rc && bind(dc,rc)) {
            // The platform GL header hides desktop prototypes in the Store partition.
            auto renderer = entry<const unsigned char* (WINAPI*)(unsigned)>(module,"glGetString");
            auto color = entry<void (WINAPI*)(float,float,float,float)>(module,"glClearColor");
            auto clear = entry<void (WINAPI*)(unsigned)>(module,"glClear");
            auto enable = entry<void (WINAPI*)(unsigned)>(module,"glEnable");
            auto scissor = entry<void (WINAPI*)(int,int,int,int)>(module,"glScissor");
            const char* driver = renderer ? reinterpret_cast<const char*>(renderer(0x1F01 /* GL_RENDERER */)) : nullptr;
            result = "wgl-gl-dispatch";
            if (color && clear && enable && scissor && driver && std::strstr(driver,"softpipe") && proc("glCreateShader")) {
                color(0,0,1,1); clear(0x4000 /* GL_COLOR_BUFFER_BIT */);
                enable(0x0C11 /* GL_SCISSOR_TEST */); scissor(0,0,5,4);
                color(0,1,0,1); clear(0x4000);
                result = swap(dc) && target.matched ? "passed" : "wgl-swap";
            }
        }
        if (rc && (!bind(nullptr,nullptr) || !drop(rc))) result = "wgl-teardown";
        if (registered && !remove(dc)) result = "wgl-release-dc";
    }
    FreeLibrary(module);
    return result;
}
