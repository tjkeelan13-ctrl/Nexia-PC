// Source-built stand-ins identify the module that actually received the call.
// They create no real OpenGL contexts and never call the operating system's GL.
#include "api.h"

static thread_local void* current = nullptr;

extern "C" __declspec(dllexport) void* WINAPI wglCreateContext(void* dc) {
#ifdef NX_PROBE_ONLY
    return nullptr;
#else
    return dc;
#endif
}
extern "C" __declspec(dllexport) BOOL WINAPI wglMakeCurrent(void* dc, void* ctx) {
#ifdef NX_PROBE_ONLY
    return FALSE;
#else
    if (dc != ctx) return FALSE;
    current = ctx;
    return TRUE;
#endif
}
extern "C" __declspec(dllexport) BOOL WINAPI wglDeleteContext(void* ctx) {
    return ctx && !current;
}
extern "C" __declspec(dllexport) const unsigned char* WINAPI glGetString(unsigned name) {
#ifdef NX_PROBE_ONLY
    return nullptr;
#else
    static const unsigned char version[] = "Nexia fixture";
    return current && name == glVersion ? version : nullptr;
#endif
}
extern "C" __declspec(dllexport) unsigned WINAPI glFixtureScalarNexia() {
    return 37;
}
extern "C" __declspec(dllexport) FARPROC WINAPI wglGetProcAddress(const char* name) {
#ifdef NX_PROBE_ONLY
    return nullptr;
#else
    return current && name && std::strcmp(name, extName) == 0 ?
        reinterpret_cast<FARPROC>(glFixtureScalarNexia) : nullptr;
#endif
}
