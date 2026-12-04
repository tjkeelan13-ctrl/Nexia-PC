// Exercise the actual exported functions on Windows; use the same implementation on Linux.
#include "nexia_gl_drawable.h"
#include <GL/osmesa.h>
#include <GL/glext.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#endif

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL L%d: %s\n", __LINE__, #expr); std::abort(); } } while (0)
extern "C" {
void* NEXIA_GL_CALL NexiaWglCreateContext(void*);
int NEXIA_GL_CALL NexiaWglDeleteContext(void*);
int NEXIA_GL_CALL NexiaWglShareLists(void*, void*);
int NEXIA_GL_CALL NexiaWglMakeCurrent(void*, void*);
void* NEXIA_GL_CALL NexiaWglGetCurrentContext();
void* NEXIA_GL_CALL NexiaWglGetCurrentDC();
OSMESAproc NEXIA_GL_CALL NexiaWglGetProcAddress(const char*);
}

struct Api {
#define MEMBER(name) decltype(&name) name##Fn;
    MEMBER(NexiaGlRegisterDrawable) MEMBER(NexiaGlSwapBuffers) MEMBER(NexiaGlUnregisterDrawable)
    MEMBER(NexiaWglCreateContext) MEMBER(NexiaWglShareLists) MEMBER(NexiaWglMakeCurrent) MEMBER(NexiaWglGetCurrentDC)
    MEMBER(NexiaWglGetCurrentContext) MEMBER(NexiaWglDeleteContext) MEMBER(NexiaWglGetProcAddress)
    MEMBER(glClearColor) MEMBER(glClear) MEMBER(glFinish) MEMBER(glGetString) MEMBER(glGetIntegerv) MEMBER(glGetError)
    MEMBER(glBindTexture) MEMBER(glGenTextures) MEMBER(glIsTexture)
    MEMBER(glBegin) MEMBER(glVertex2f) MEMBER(glEnd)
#undef MEMBER

    explicit Api(const char* path) {
#ifdef _WIN32
        auto dll = LoadLibraryExA(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        CHECK(dll);
#define LOAD(name, entry) name##Fn = reinterpret_cast<decltype(name##Fn)>(GetProcAddress(dll, entry)); CHECK(name##Fn)
#else
        (void)path;
#define LOAD(name, entry) name##Fn = &name
#endif
#define WGL(name) LOAD(NexiaWgl##name, "wgl" #name)
        WGL(CreateContext); WGL(ShareLists); WGL(MakeCurrent); WGL(GetCurrentDC);
        WGL(GetCurrentContext); WGL(DeleteContext); WGL(GetProcAddress);
#define DIRECT(name) LOAD(name, #name)
        DIRECT(NexiaGlRegisterDrawable); DIRECT(NexiaGlSwapBuffers); DIRECT(NexiaGlUnregisterDrawable);
        DIRECT(glClearColor); DIRECT(glClear); DIRECT(glFinish); DIRECT(glGetString); DIRECT(glGetIntegerv);
        DIRECT(glGetError); DIRECT(glGenTextures); DIRECT(glBindTexture); DIRECT(glIsTexture);
        DIRECT(glBegin); DIRECT(glVertex2f); DIRECT(glEnd);
#undef WGL
#undef DIRECT
#undef LOAD
    }
    template<class T> T proc(const char* name) {
        auto p = reinterpret_cast<T>(NexiaWglGetProcAddressFn(name));
        CHECK(p);
        return p;
    }
};

struct Receiver {
    unsigned count = 0, expectedWidth = 16;
    unsigned char first[4]{}, last[4]{};
    bool accept = true;
    std::array<unsigned char, 16 * 16 * 4> frame{};
};
static int NEXIA_GL_CALL receive(void* arg, const unsigned char* pixels, size_t bytes,
    uint32_t w, uint32_t h, uint32_t pitch, NexiaGlRowOrigin origin) {
    auto& r = *static_cast<Receiver*>(arg);
    CHECK(w == r.expectedWidth && h == 16 && pitch == w * 4 && bytes == size_t(h) * pitch);
    CHECK(origin == NEXIA_GL_BOTTOM_UP && pixels && bytes <= r.frame.size());
    std::memcpy(r.frame.data(), pixels, bytes);
    std::memcpy(r.first, pixels, 4);
    std::memcpy(r.last, pixels + bytes - 4, 4);
    ++r.count;
    return r.accept;
}
static void triangle(Api& a) {
    const auto createShader = a.proc<PFNGLCREATESHADERPROC>("glCreateShader");
    const auto shaderSource = a.proc<PFNGLSHADERSOURCEPROC>("glShaderSource");
    const auto compile = a.proc<PFNGLCOMPILESHADERPROC>("glCompileShader");
    const auto shaderInfo = a.proc<PFNGLGETSHADERIVPROC>("glGetShaderiv");
    const auto makeProgram = a.proc<PFNGLCREATEPROGRAMPROC>("glCreateProgram");
    const auto attach = a.proc<PFNGLATTACHSHADERPROC>("glAttachShader");
    const auto link = a.proc<PFNGLLINKPROGRAMPROC>("glLinkProgram");
    const auto programInfo = a.proc<PFNGLGETPROGRAMIVPROC>("glGetProgramiv");
    const auto use = a.proc<PFNGLUSEPROGRAMPROC>("glUseProgram");
    auto p = makeProgram();
    CHECK(p);
    for (GLenum kind : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        auto s = createShader(kind);
        CHECK(s);
        const char* text = kind == GL_VERTEX_SHADER ? "#version 110\nvoid main(){gl_Position=gl_Vertex;}" :
            "#version 110\nvoid main(){gl_FragColor=vec4(1.,0.,0.,1.);}";
        shaderSource(s, 1, &text, nullptr);
        compile(s);
        GLint ok;
        shaderInfo(s, GL_COMPILE_STATUS, &ok);
        CHECK(ok);
        attach(p, s);
    }
    link(p);
    GLint linked;
    programInfo(p, GL_LINK_STATUS, &linked);
    CHECK(linked);
    use(p);
    a.glClearColorFn(0, 0, 1, 1);
    a.glClearFn(GL_COLOR_BUFFER_BIT);
    a.glBeginFn(GL_TRIANGLES);
    a.glVertex2fFn(-1,-1); a.glVertex2fFn(1,-1); a.glVertex2fFn(-1,1);
    a.glEndFn();
    CHECK(a.glGetErrorFn() == GL_NO_ERROR);
}
int main(int argc, char** argv) {
#ifdef _WIN32
    CHECK(argc == 2);
#else
    (void)argc;
#endif
    Api a(argv[1]);
    int first, second;
    void* dc = &first;
    Receiver r;
    CHECK(!a.NexiaWglGetProcAddressFn("glCreateShader") && !a.NexiaWglCreateContextFn(dc));
    CHECK(!a.NexiaGlRegisterDrawableFn(dc, 16, 16, nullptr, &r));
    CHECK(!a.NexiaGlRegisterDrawableFn(dc, UINT32_MAX, UINT32_MAX, receive, &r));
    CHECK(a.NexiaGlRegisterDrawableFn(dc, 16, 16, receive, &r));
    CHECK(!a.NexiaGlRegisterDrawableFn(dc,16,16,receive,&r));
    void* c = a.NexiaWglCreateContextFn(dc);
    void* shared = a.NexiaWglCreateContextFn(dc);
    CHECK(c && shared && c != shared && a.NexiaWglShareListsFn(c, shared));
    CHECK(a.NexiaWglMakeCurrentFn(dc, c));
    CHECK(a.NexiaWglGetCurrentDCFn() == dc && a.NexiaWglGetCurrentContextFn() == c);
    CHECK(!a.NexiaGlUnregisterDrawableFn(dc));
    CHECK(!a.NexiaWglGetProcAddressFn("glThisFunctionDoesNotExistNEXIA"));
    CHECK(!a.NexiaWglGetProcAddressFn("wglBogusARB") && !a.NexiaWglGetProcAddressFn("OSMesaMakeCurrent"));
    CHECK(std::strstr(reinterpret_cast<const char*>(a.glGetStringFn(GL_RENDERER)), "softpipe"));
    GLint depth = 0, stencil = 0;
    a.glGetIntegervFn(GL_DEPTH_BITS,&depth); a.glGetIntegervFn(GL_STENCIL_BITS,&stencil);
    CHECK(depth == 24 && stencil == 8);
    std::thread other([&] {
        CHECK(!a.NexiaWglMakeCurrentFn(dc,c) && !a.NexiaWglDeleteContextFn(c) &&
              !a.NexiaGlSwapBuffersFn(dc) && !a.NexiaWglGetCurrentContextFn());
    });
    other.join();
    GLuint tex;
    a.glGenTexturesFn(1, &tex);
    a.glBindTextureFn(GL_TEXTURE_2D, tex);
    triangle(a);
    CHECK(!a.NexiaGlSwapBuffersFn(&second));
    CHECK(a.NexiaGlSwapBuffersFn(dc) && r.count == 1);
    for (unsigned y=0; y<16; ++y) for (unsigned x=0; x<16; ++x) {
        if (x+y == 15) continue;
        auto p = &r.frame[(y*16+x)*4];
        const bool red = x+y < 15;
        CHECK(p[0] == (red?255:0) && p[1] == 0 && p[2] == (red?0:255) && p[3] == 255);
    }
    r.accept = false;
    CHECK(!a.NexiaGlSwapBuffersFn(dc) && r.count == 2);
    CHECK(!a.NexiaWglMakeCurrentFn(&second, c) && !a.NexiaWglGetCurrentContextFn());
    CHECK(a.NexiaWglMakeCurrentFn(dc, shared));
    CHECK(a.glIsTextureFn(tex));
    CHECK(!a.NexiaWglShareListsFn(shared,c));
    CHECK(a.NexiaWglDeleteContextFn(shared) && !a.NexiaWglGetCurrentContextFn());
    CHECK(!a.NexiaWglDeleteContextFn(shared));
    CHECK(a.NexiaGlUnregisterDrawableFn(dc));
    r.expectedWidth=8;
    r.accept=true;
    CHECK(a.NexiaGlRegisterDrawableFn(dc,8,16,receive,&r));
    std::thread moving([&] {
        CHECK(a.NexiaWglMakeCurrentFn(dc,c) && a.glIsTextureFn(tex));
        a.glClearColorFn(0,1,0,1); a.glClearFn(GL_COLOR_BUFFER_BIT);
        CHECK(a.NexiaGlSwapBuffersFn(dc) && r.first[1]==255 && r.last[1]==255);
        // TLS releases the binding when the render thread exits.
    });
    moving.join();
    CHECK(a.NexiaWglMakeCurrentFn(dc,c));
    CHECK(a.NexiaWglMakeCurrentFn(nullptr,nullptr) && a.NexiaWglDeleteContextFn(c));
    CHECK(a.NexiaGlUnregisterDrawableFn(dc) && !a.NexiaGlSwapBuffersFn(dc));
    std::puts("WGL / real Mesa: 240 exact shader pixels, shared texture, cross-thread ownership, resize, present errors and teardown passed.");
}
