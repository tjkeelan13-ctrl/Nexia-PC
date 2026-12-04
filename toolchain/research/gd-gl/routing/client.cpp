// Normal Windows-loaded DLL with ordinary (load-time) imports. Calling the
// client's exports doesn't re-resolve its imported functions.
#include "api.h"
extern "C" __declspec(dllimport) void* WINAPI wglCreateContext(void*);
extern "C" __declspec(dllimport) BOOL WINAPI wglMakeCurrent(void*, void*);
extern "C" __declspec(dllimport) BOOL WINAPI wglDeleteContext(void*);
extern "C" __declspec(dllimport) const unsigned char* WINAPI glGetString(unsigned);
extern "C" __declspec(dllimport) FARPROC WINAPI wglGetProcAddress(const char*);
extern "C" __declspec(dllexport) void* WINAPI ClientCreate(void* dc) {
    return wglCreateContext(dc);
}
extern "C" __declspec(dllexport) BOOL WINAPI ClientBind(void* dc, void* ctx) {
    return wglMakeCurrent(dc, ctx);
}
extern "C" __declspec(dllexport) BOOL WINAPI ClientDestroy(void* ctx) {
    return wglDeleteContext(ctx);
}
extern "C" __declspec(dllexport) const unsigned char* WINAPI ClientVersion(unsigned name) {
    return glGetString(name);
}
extern "C" __declspec(dllexport) FARPROC WINAPI ClientResolve(const char* name) {
    return wglGetProcAddress(name);
}
