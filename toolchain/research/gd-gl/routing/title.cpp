#include "api.h"
#include <cstdio>

extern "C" __declspec(dllimport) void* WINAPI wglCreateContext(void*);
extern "C" __declspec(dllimport) BOOL WINAPI wglMakeCurrent(void*, void*);
extern "C" __declspec(dllimport) BOOL WINAPI wglDeleteContext(void*);
extern "C" __declspec(dllimport) const unsigned char* WINAPI glGetString(unsigned);
extern "C" __declspec(dllimport) BOOL WINAPI BeginFixtureSession(HMODULE, void*);
extern "C" __declspec(dllimport) BOOL WINAPI EndFixtureSession();

int main(int argc, char** argv) {
    int dc = 0;
    if (argc != 2 || wglCreateContext(&dc) || glGetString(glVersion)) return 1;
    HMODULE backend = LoadLibraryA(argv[1]);
    if (!backend || !BeginFixtureSession(backend, &dc)) return 2;
    auto ctx = wglCreateContext(&dc);
    if (!ctx || !wglMakeCurrent(&dc, ctx) || !glGetString(glVersion)) return 3;
    if (!wglMakeCurrent(nullptr, nullptr) || !wglDeleteContext(ctx) || !EndFixtureSession()) return 4;
    FreeLibrary(backend);
    if (wglCreateContext(&dc) || glGetString(glVersion)) return 5;
    std::puts("Startup-bound executable imports followed session selection.");
    return 0;
}
