// Exercise pinned GLFW against the same DLL entry points used by a Windows game.
// The host owns the surrogate DC and captures only the synthetic fixture frame.
#include "mesa_drawable.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <GL/gl.h>
#include <cstdio>
#include <cstring>

static constexpr unsigned width = 37, height = 19;
static nexiagl::MesaDrawable drawable;
static nexiagl::DrawableApi api{};
static const wchar_t* dllPath;
static HWND owner;
static int token;
static unsigned acquired, releases, selections, shown;
static int passedFrame;
static bool allowSurface;

static int fail(int code, const char* stage) {
    std::fprintf(stderr, "GLFW/Mesa failure %d (%s); DC acquired=%u released=%u, formats=%u, swaps=%u, exact=%d\n",
                 code, stage, acquired, releases, selections, shown, passedFrame);
    return code;
}

static int NEXIA_GL_CALL submit(void*, const unsigned char* p, size_t n, uint32_t w, uint32_t h,
                                uint32_t pitch, NexiaGlRowOrigin origin) {
    if (!p || w != width || h != height || pitch != w*4 || n != size_t(pitch)*h) return 0;
    ++shown;
    bool exact = true;
    for (unsigned y=0; y<h; ++y) {
        const unsigned row = origin == NEXIA_GL_TOP_DOWN ? h-1-y : y;
        for (unsigned x=0; x<w; ++x) {
            const unsigned char* pixel = p + row*pitch + x*4;
            const bool green = x<5 && y<4;
            exact &= pixel[0]==0 && pixel[1]==(green?255:0) && pixel[2]==(green?0:255) && pixel[3]==255;
        }
    }
    if (exact) ++passedFrame;
    return 1;
}

extern "C" HMODULE WINAPI ProbeLoadOpenGL(LPCWSTR name) {
    if (wcscmp(name,L"opengl32.dll") != 0) return nullptr;
    return LoadLibraryExW(dllPath,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
}
extern "C" HDC WINAPI ProbeGetDC(HWND w) {
    if (!allowSurface) return nullptr;
    if (!owner) {
        if (!drawable.attach(w, reinterpret_cast<HDC>(&token), width,height,api,submit,nullptr)) return nullptr;
        owner = w;
    }
    HDC dc = drawable.acquire(w);
    if (dc) ++acquired;
    return dc;
}
extern "C" int WINAPI ProbeReleaseDC(HWND w,HDC dc) {
    const int ok=drawable.release(w,dc);
    if (ok) ++releases;
    return ok;
}
extern "C" int WINAPI ProbeDescribePixelFormat(HDC dc,int i,UINT size,PIXELFORMATDESCRIPTOR* p) {
    return drawable.describe(dc,i,size,p);
}
extern "C" BOOL WINAPI ProbeSetPixelFormat(HDC dc,int i,const PIXELFORMATDESCRIPTOR*) {
    auto requested = nexiagl::MesaDrawable::format();
    if (drawable.get(dc) != 0 || drawable.choose(dc, &requested) != 1) return FALSE;
    requested.dwFlags |= PFD_STEREO;
    if (drawable.choose(dc, &requested) || drawable.set(dc, 2)) return FALSE;
    if (!drawable.set(dc, i) || drawable.get(dc) != 1 || drawable.set(dc, i)) return FALSE;
    ++selections;
    return TRUE;
}
extern "C" BOOL WINAPI ProbeSwapBuffers(HDC dc) { return drawable.swap(dc); }

template<class T> static T load(HMODULE m,const char* name) {
    return reinterpret_cast<T>(GetProcAddress(m,name));
}

int wmain(int argc,wchar_t** argv) {
    if (argc!=2) return 1;
    // CMake normalizes FILEPATH cache entries to forward slashes. The loader's
    // LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR flag requires a fully qualified native path.
    for (auto* c = argv[1]; *c; ++c) {
        if (*c == L'/') *c = L'\\';
    }
    dllPath=argv[1];
    glfwSetErrorCallback([](int code, const char* message) {
        std::fprintf(stderr, "GLFW error 0x%x: %s\n", code, message);
    });
    HMODULE m=ProbeLoadOpenGL(L"opengl32.dll");
    if (!m) {
        std::fprintf(stderr, "LoadLibraryExW failed: %lu\n", GetLastError());
        return fail(2, "load staged provider");
    }
    api={load<decltype(api.registerDc)>(m,"NexiaGlRegisterDrawable"),
         load<decltype(api.unregisterDc)>(m,"NexiaGlUnregisterDrawable"),
         load<decltype(api.swap)>(m,"NexiaGlSwapBuffers")};
    if (!api.registerDc || !api.unregisterDc || !api.swap) return fail(3, "find drawable entry points");
    if (!glfwInit()) return fail(3, "initialize GLFW");
    glfwWindowHint(GLFW_VISIBLE,GL_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,2);
    // When the title has no host drawable, GLFW must fail before selecting a format.
    if (glfwCreateWindow(width,height,"No drawable",nullptr,nullptr) || selections) return fail(4, "window without drawable");
    allowSurface=true;
    auto window=glfwCreateWindow(width,height,"Nexia Mesa client",nullptr,nullptr);
    if (!window) return fail(5, "create window with drawable");
    glfwMakeContextCurrent(window);
    // Fetch legacy functions from DLL exports, just as a pre-GL2 Windows binary does.
    auto getString=load<decltype(&glGetString)>(m,"glGetString");
    auto clear=load<decltype(&glClear)>(m,"glClear");
    auto clearColor=load<decltype(&glClearColor)>(m,"glClearColor");
    auto enable=load<decltype(&glEnable)>(m,"glEnable");
    auto scissor=load<decltype(&glScissor)>(m,"glScissor");
    if (!getString || !clear || !clearColor || !enable || !scissor || !glfwGetProcAddress("glCreateShader")) return fail(6, "retrieve GL entry points");
    auto renderer=reinterpret_cast<const char*>(getString(GL_RENDERER));
    if (!renderer || !strstr(renderer,"softpipe")) return fail(7, "select softpipe");
    clearColor(0,0,1,1); clear(GL_COLOR_BUFFER_BIT);
    enable(GL_SCISSOR_TEST); scissor(0,0,5,4);
    clearColor(0,1,0,1); clear(GL_COLOR_BUFFER_BIT);
    glfwSwapBuffers(window);
    if (passedFrame!=1 || shown==0 || selections!=1) return fail(8, "present the expected pixels");
    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    if (acquired!=releases || !drawable.detach() || drawable.acquire(owner)) return fail(9, "release drawable");
    glfwTerminate();
    FreeLibrary(m);
    std::puts("GLFW 3.1.2 created a real Mesa WGL context, used legacy DLL exports and GL2 lookup, and submitted 703 correct pixels.");
}
