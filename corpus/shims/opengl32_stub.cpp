// Stub opengl32.dll for Greenhouse guests that IMPORT opengl32 for capability
// probing but don't actually need working OpenGL.
//
// UnityPlayer.dll on Windows always imports six wgl functions at link time --
// wglCreateContext etc. -- and uses them to probe whether an OpenGL context is
// available. If it can't create a GL context it falls back to D3D11, which is
// exactly what we want (Unity 2022 uses D3D11 by default anyway; we route it
// through the D3D11On12 bridge).
//
// The Xbox UWP app container does not ship opengl32.dll at all, so
// UnityPlayer.dll fails to load with ERROR_MOD_NOT_FOUND before its DllMain
// even runs. This stub satisfies the loader's dependency check; every entry
// point returns NULL/FALSE so any probe treats GL as unavailable.
#include <windows.h>

#ifdef GH_NEXIA_MESA
// Keep Unity probes cheap. Only the opted-in guest binds the packaged WGL
// provider. The module is pinned by the host for as long as calls can be live.
static void* volatile provider;
static void* volatile onCurrent;
template<class Fn> static Fn resolve(const char* name)
{
    HMODULE dll = (HMODULE)InterlockedCompareExchangePointer(&provider, nullptr, nullptr);
    return dll ? reinterpret_cast<Fn>(GetProcAddress(dll, name)) : nullptr;
}
#endif

static volatile LONG failedContext = 0;
extern "C" {

// The launcher samples only the copy inside its own MSIX, once per session.
__declspec(dllexport) BOOL WINAPI NexiaTakeFailedGlContext()
{
    return InterlockedExchange(&failedContext, 0) != 0;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }

#ifdef GH_NEXIA_MESA
using Current = void (WINAPI*)(HDC);
__declspec(dllexport) void WINAPI NexiaSelectGlProvider(HMODULE dll, Current notify)
{
    InterlockedExchangePointer(&onCurrent, (void*)notify);
    InterlockedExchangePointer(&provider, dll);
}
__declspec(dllexport) PROC WINAPI wglGetProcAddress(LPCSTR name)
{
    auto fn = resolve<decltype(&wglGetProcAddress)>("wglGetProcAddress");
    return fn ? fn(name) : nullptr;
}
__declspec(dllexport) BOOL WINAPI wglDeleteContext(HGLRC context)
{
    auto fn = resolve<decltype(&wglDeleteContext)>("wglDeleteContext");
    return fn && fn(context);
}
__declspec(dllexport) BOOL WINAPI wglMakeCurrent(HDC dc, HGLRC context)
{
    auto fn = resolve<decltype(&wglMakeCurrent)>("wglMakeCurrent");
    if (!fn || !fn(dc, context)) return FALSE;
    auto notify = (Current)InterlockedCompareExchangePointer(&onCurrent, nullptr, nullptr);
    if (context && dc && notify) notify(dc);
    return TRUE;
}
__declspec(dllexport) HDC WINAPI wglGetCurrentDC()
{
    auto fn = resolve<decltype(&wglGetCurrentDC)>("wglGetCurrentDC");
    return fn ? fn() : nullptr;
}
__declspec(dllexport) HGLRC WINAPI wglCreateContext(HDC dc)
{
    auto fn = resolve<decltype(&wglCreateContext)>("wglCreateContext");
    if (fn) if (auto context = fn(dc)) return context;
    InterlockedExchange(&failedContext, 1);
    return nullptr;
}
__declspec(dllexport) HGLRC WINAPI wglGetCurrentContext()
{
    auto fn = resolve<decltype(&wglGetCurrentContext)>("wglGetCurrentContext");
    return fn ? fn() : nullptr;
}
__declspec(dllexport) BOOL WINAPI wglShareLists(HGLRC source, HGLRC target)
{
    auto fn = resolve<decltype(&wglShareLists)>("wglShareLists");
    return fn && fn(source, target);
}
#else
// The six functions UnityPlayer.dll imports.
__declspec(dllexport) PROC   WINAPI wglGetProcAddress(LPCSTR)      { return nullptr; }
__declspec(dllexport) BOOL   WINAPI wglDeleteContext(HGLRC)        { return FALSE;   }
__declspec(dllexport) BOOL   WINAPI wglMakeCurrent(HDC, HGLRC)     { return FALSE;   }
__declspec(dllexport) HDC    WINAPI wglGetCurrentDC(void)          { return nullptr; }
__declspec(dllexport) HGLRC  WINAPI wglCreateContext(HDC)
{
    InterlockedExchange(&failedContext, 1);
    return nullptr;
}
__declspec(dllexport) HGLRC  WINAPI wglGetCurrentContext(void)     { return nullptr; }

#endif
}
