// Run with the staged Nexia GL files and the x64 VC framework in a scratch
// directory. No commercial game or graphics hardware required.
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <cstdio>
#include "gh_mesa_guest.h"
#include "gl/presentation/rgba_scale.h"

#include "gh_crash_trace.h"
static int notifications, frames, swaps;
static bool g_guestSessionLive = true;
static struct { bool ready = true, guest12 = false; } g_gfx;
static void GhRecordWindowMilestone(ghcollect::TraceEvent event)
{
    if (event == ghcollect::TraceEvent::GlCurrent) ++notifications;
    if (event == ghcollect::TraceEvent::GlSwap) ++swaps;
}
static HRESULT GfxPresent(UINT, const nexiagl::Frame* f)
{
    const auto [rgba, bytes, w, h, pitch, origin] = *f;
    assert(rgba && w == 48 && h == 32 && pitch == w*4 && bytes == h*pitch);
    assert(origin == NEXIA_GL_BOTTOM_UP);
    for (size_t i = 0; i < bytes; i += 4)
        assert(rgba[i] == 0 && rgba[i+1] == 255 && rgba[i+2] == 0 && rgba[i+3] == 255);
    ++frames;
    return S_OK;
}
#include "gh_mesa_gdi.h"

// A second process avoids coupling WARP's own imports to the guest proxy.
static void checkUpload()
{
    const auto d3d = LoadLibraryW(L"d3d11.dll");
    const auto create = (decltype(&D3D11CreateDevice))GetProcAddress(d3d, "D3D11CreateDevice");
    ID3D11Device* device{};
    ID3D11DeviceContext* context{};
    assert(create && SUCCEEDED(create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                      D3D11_SDK_VERSION, &device, nullptr, &context)));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 4; desc.Height = 2; desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D *target{}, *readback{};
    assert(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target)));
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    assert(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &readback)));
    nexiagl::Uploader upload;
    const unsigned char source[] = {0,255,0,255, 0,255,0,255, 0,0,255,255, 0,0,255,255};
    nexiagl::Frame data{source, sizeof(source)-1, 2, 2, 8, NEXIA_GL_BOTTOM_UP};
    assert(upload.Upload(context, target, data) == E_INVALIDARG);
    data.bytes++;
    assert(SUCCEEDED(upload.Upload(context, target, data)));
    context->CopyResource(readback, target);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    assert(SUCCEEDED(context->Map(readback, 0, D3D11_MAP_READ, 0, &mapped)));
    for (unsigned y = 0; y < 2; ++y) {
        const auto row = (const unsigned char*)mapped.pData + y * mapped.RowPitch;
        for (unsigned x = 0; x < 4; ++x) {
            const bool inside = x == 1 || x == 2;
            const auto pixel = row + x*4;
            assert(pixel[0] == 0 && pixel[1] == (inside && y ? 255 : 0) &&
                   pixel[2] == (inside && !y ? 255 : 0) && pixel[3] == 255);
        }
    }
    context->Unmap(readback, 0);
    {
        nexiagl::GpuScale scale;
        assert(!scale.Draw(context,target,data)); // 1:1 into 2:1 uses aspect-fit fallback
        const unsigned char testPixels[]={255,0,0,255, 255,0,0,255, 0,0,255,255, 0,0,255,255,
                                     0,255,0,255, 0,255,0,255, 255,255,255,255, 255,255,255,255};
        nexiagl::Frame frame{testPixels,sizeof(testPixels),4,2,16,NEXIA_GL_BOTTOM_UP};
        target->Release(); readback->Release();
        desc.Width=8; desc.Height=4; desc.Usage=D3D11_USAGE_DEFAULT;
        desc.CPUAccessFlags=0; desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&target)));
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ; desc.Usage=D3D11_USAGE_STAGING; desc.BindFlags=0;
        assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&readback)));
        frame.bytes--;
        assert(!scale.Draw(context,target,frame));
        frame.bytes++;
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
        for(int n=0;n<2;n++) {
            assert(scale.Draw(context,target,frame));
            if (n==1) assert(SUCCEEDED(upload.Upload(context,target,frame)));
            D3D11_PRIMITIVE_TOPOLOGY topo{};
            context->IAGetPrimitiveTopology(&topo);
            assert(topo==D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
            context->CopyResource(readback,target);
            assert(SUCCEEDED(context->Map(readback,0,D3D11_MAP_READ,0,&mapped)));
            for (unsigned y : {0u,3u}) for (unsigned x : {0u,7u}) {
                const auto pixel=(const unsigned char*)mapped.pData + y*mapped.RowPitch + x*4;
                assert(!memcmp(pixel,testPixels+(y==0 ? 16:0)+(x==0 ? 0:12),4));
            }
            context->Unmap(readback,0);
        }
        puts("OpenGL GPU upscale, origin, bounds, state restoration and command reuse passed");
    }
    readback->Release(); target->Release(); context->Release(); device->Release();
    FreeLibrary(d3d);
    puts("D3D11 upload, bounds, orientation and aspect fit passed");
}
// Draw through the packaged GL implementation, including shader translation,
// a filtered texture, modulation and premultiplied-alpha blending.
static void checkSprite(HMODULE dll, PROC (WINAPI *get)(LPCSTR),int width=48,int height=32)
{
#define CORE(name, ...) auto name = (void(WINAPI*)(__VA_ARGS__))GetProcAddress(dll, #name); assert(name)
#define EXT(result, name, ...) auto name = (result(WINAPI*)(__VA_ARGS__))get(#name); assert(name)
    EXT(unsigned, glCreateShader, unsigned);
    EXT(void, glShaderSource, unsigned,int,const char* const*,const int*);
    EXT(void, glCompileShader, unsigned);
    EXT(unsigned, glCreateProgram);
    EXT(void, glAttachShader, unsigned,unsigned);
    EXT(void, glLinkProgram, unsigned);
    EXT(void, glUseProgram, unsigned);
    EXT(void, glGetProgramiv, unsigned,unsigned,int*);
    EXT(void, glDeleteShader, unsigned);
    EXT(void, glDeleteProgram, unsigned);
    CORE(glGenTextures, int,unsigned*);
    CORE(glBindTexture, unsigned,unsigned);
    CORE(glDeleteTextures, int,const unsigned*);
    CORE(glTexImage2D, unsigned,int,int,int,int,int,unsigned,unsigned,const void*);
    CORE(glTexParameteri, unsigned,unsigned,int);
    CORE(glViewport, int,int,int,int);
    CORE(glClearColor, float,float,float,float);
    CORE(glClear, unsigned);
    CORE(glEnable, unsigned);
    CORE(glDisable, unsigned);
    CORE(glBlendFunc, unsigned,unsigned);
    CORE(glColor4f, float,float,float,float);
    CORE(glBegin, unsigned);
    CORE(glTexCoord2f, float,float);
    CORE(glVertex2f, float,float);
    CORE(glEnd);
    CORE(glReadPixels, int,int,int,int,unsigned,unsigned,void*);
#undef EXT
#undef CORE
    const auto program = glCreateProgram();
    auto attach = [&](unsigned type, const char* body) {
        const auto shader = glCreateShader(type);
        glShaderSource(shader,1,&body,nullptr);
        glCompileShader(shader);
        glAttachShader(program,shader);
        glDeleteShader(shader);
    };
    attach(0x8b31, "#version 110\nvarying vec2 uv; varying vec4 tint; void main(){"
                   "gl_Position=gl_Vertex; uv=gl_MultiTexCoord0.xy; tint=gl_Color; }");
    attach(0x8b30, "#version 110\nuniform sampler2D tex; varying vec2 uv; varying vec4 tint;"
                   "void main(){ gl_FragColor=tint*texture2D(tex,uv); }");
    glLinkProgram(program);
    int linked = 0;
    glGetProgramiv(program,0x8b82,&linked);
    assert(linked);
    glUseProgram(program);
    const unsigned char data[] = {128,64,32,128, 64,32,96,128, 128,64,32,128, 64,32,96,128};
    unsigned texture = 0;
    glGenTextures(1,&texture);
    glBindTexture(0xde1,texture);
    for (auto wrap : {0x2802,0x2803}) glTexParameteri(0xde1,wrap,0x812f);
    for (auto filter : {0x2800,0x2801}) glTexParameteri(0xde1,filter,0x2601);
    glTexImage2D(0xde1,0,0x1908,2,2,0,0x1908,0x1401,data);
    glViewport(0,0,width,height);
    glClearColor(0,0,32.0f/255,0);
    glClear(0x4000);
    glEnable(0xbe2);
    glBlendFunc(1,0x0303);
    glColor4f(0.5f,1,1,1);
    glBegin(7);
    glTexCoord2f(0,0); glVertex2f(-1,-1);
    glTexCoord2f(1,0); glVertex2f( 1,-1);
    glTexCoord2f(1,1); glVertex2f( 1, 1);
    glTexCoord2f(0,1); glVertex2f(-1, 1);
    glEnd();
    unsigned char pixel[4]{};
    for (int x : {0,width/2,width-1}) {
        glReadPixels(x,height/2,1,1,0x1908,0x1401,pixel);
        // The center lies half a pixel past the midpoint. Blue includes the destination.
        const int expected[][4] = {{64,64,48,128},{48,48,80,128},{32,32,112,128}};
        const auto& ref = expected[x==0 ? 0 : (x==width/2 ? 1 : 2)];
        for (int c=0;c<4;++c) assert(abs(int(pixel[c])-ref[c])<=1);
    }
    glDisable(0xbe2);
    glColor4f(1,1,1,1);
    glUseProgram(0);
    glDeleteProgram(program);
    glDeleteTextures(1,&texture);
    puts("OpenGL filtered sprite, shader and premultiplied blend readback passed");
}

int main(int argc, char** argv)
{
    if (argc == 2 && !strcmp(argv[1], "--upload")) { checkUpload(); return 0; }
    wchar_t cwd[1024]{};
    assert(GetCurrentDirectoryW(1024, cwd) < 1024);
    std::wstring dir = std::wstring(cwd) + L"\\";
    HMODULE dll = LoadLibraryExW((dir + L"opengl32.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    assert(dll);
    const auto create = (HGLRC(WINAPI*)(HDC))GetProcAddress(dll, "wglCreateContext");
    const auto bind = (BOOL(WINAPI*)(HDC,HGLRC))GetProcAddress(dll, "wglMakeCurrent");
    const auto destroy = (BOOL(WINAPI*)(HGLRC))GetProcAddress(dll, "wglDeleteContext");
    const auto get = (PROC(WINAPI*)(LPCSTR))GetProcAddress(dll, "wglGetProcAddress");
    const auto declined = (BOOL(WINAPI*)())GetProcAddress(dll, "NexiaTakeFailedGlContext");
    assert(create && bind && destroy && get && declined && !create(nullptr) && declined() && !declined());
    auto& guest = g_glGuest;
    const HWND window = (HWND)(uintptr_t)17;
    HDC previous{};
    assert(!guest.start(dir + L"other\\", dll, window, 48, 32, GhGlPresent, GhGlCurrent));
    assert(!guest.start(dir, dll, window, 5000, 32, GhGlPresent, GhGlCurrent));
    for (int session = 1; session <= 2; ++session) {
        if (!guest.start(dir, dll, window, 48, 32, GhGlPresent, GhGlCurrent)) {
            std::fprintf(stderr, "GL provider load failed (%lu)\n", GetLastError());
            return 1;
        }
        assert(!guest.acquire(nullptr) && !get("glCreateShader") && !get("glGetString") &&
               !get("wglGetExtensionsStringEXT"));
        auto dc = guest.acquire(window);
        assert(dc && dc != previous && !guest.owns(previous));
        auto& surface = guest.surface;
        auto pfd = surface.format();
        assert(!Bed_SwapBuffers(dc) && !create(dc) && declined());
        assert(Bed_ChoosePixelFormat(dc, &pfd) == 1 && Bed_DescribePixelFormat(dc, 1, sizeof pfd, &pfd) == 1);
        assert(!Bed_SetPixelFormat(dc, 2, &pfd) && Bed_SetPixelFormat(dc, 1, &pfd) && !Bed_SetPixelFormat(dc, 1, &pfd) && Bed_GetPixelFormat(dc) == 1);
        // Exercise both ways of moving from the WGL probe to the game.
        // In session two the helper window keeps its own DC until teardown.
        auto probe = create(dc);
        assert(probe && bind(dc, probe));
        auto arb = (const char*(WINAPI*)(HDC))get("wglGetExtensionsStringARB");
        auto ext = (const char*(WINAPI*)())get("wglGetExtensionsStringEXT");
        assert(arb && ext && arb(dc) && ext() && !strcmp(arb(dc), ext()) && !arb(nullptr));
        assert(strstr(ext(), "WGL_ARB_extensions_string") && strstr(ext(), "WGL_EXT_extensions_string"));
        assert(!get("wglNexiaInvalidExtension") && !get("wglCreateContextAttribsARB"));
        assert(bind(nullptr, nullptr) && destroy(probe) && !ext() && !arb(dc));
        if (session == 1) assert(surface.release(window, dc));
        assert(guest.acquire(window) == dc);
        assert(Bed_SetPixelFormat(dc, 1, &pfd) && !Bed_SetPixelFormat(dc, 1, &pfd));
        auto context = create(dc);
        assert(context && bind(dc, context) && notifications == session*2);
        const auto stringFor = (const unsigned char*(WINAPI*)(unsigned))get("glGetString");
        const auto integerFor = (void(WINAPI*)(unsigned, int*))get("glGetIntegerv");
        assert(stringFor && integerFor && stringFor(0x1f02)); // GL_VERSION
        int maxTexture = 0;
        integerFor(0x0d33, &maxTexture); // GL_MAX_TEXTURE_SIZE
        assert(maxTexture > 0 && get("glClear") && !get("glGetStringUnknown"));
        assert(get("glCreateShader") && !get("glNexiaInvalidExtension"));
        const auto color = (void(WINAPI*)(float,float,float,float))GetProcAddress(dll, "glClearColor");
        const auto clear = (void(WINAPI*)(unsigned))GetProcAddress(dll, "glClear");
        assert(color && clear);
        checkSprite(dll,get);
        color(0,1,0,1);
        clear(0x4000);
        g_guestSessionLive = false;
        assert(!Bed_SwapBuffers(dc) && frames == session-1 && swaps == session-1);
        g_guestSessionLive = true;
        assert(Bed_SwapBuffers(dc) && frames == session && swaps == session && !declined());
        assert(bind(nullptr, nullptr) && destroy(context) && !Bed_SwapBuffers(dc));
        assert(surface.release(window, dc));
        if (session == 2) assert(surface.release(window, dc));
        assert(!surface.release(window, dc) && guest.stop() && !guest.enabled());
        assert(!create(dc) && declined() && !guest.acquire(window));
        previous = dc;
    }
    // Exercise both triangles across the parallel threshold. Read back
    // directly, then tear down the worker queue before a new registration.
    assert(guest.start(dir,dll,window,1920,1080,GhGlPresent,GhGlCurrent));
    auto largeDc = guest.acquire(window);
    auto largeFormat = guest.surface.format();
    assert(largeDc && Bed_SetPixelFormat(largeDc,1,&largeFormat));
    auto largeContext = create(largeDc);
    assert(largeContext && bind(largeDc,largeContext));
    checkSprite(dll,get,1920,1080);
    const auto spriteFlags = guest.takeSpriteFlags();
    fprintf(stderr,"Native 1920x1080 sprite activity %u, parallel readback test\n",spriteFlags);
    assert(spriteFlags==3 && guest.takeSpriteFlags()==0);
    assert(bind(nullptr,nullptr) && destroy(largeContext));
    assert(guest.surface.release(window,largeDc) && guest.stop());
    assert(guest.start(dir, dll, window, 48, 32, GhGlPresent, GhGlCurrent));
    assert(guest.acquire(window) && !guest.stop());
    assert(!guest.enabled() && !guest.start(dir, dll, window, 48, 32, GhGlPresent, GhGlCurrent));
    puts("Packaged OpenGL proxy, context, real RGBA swaps and second-session isolation passed");
}
