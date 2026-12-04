// The render target is ordinary caller-owned RGBA memory, with no native window.
#include <GL/osmesa.h>
#include <GL/glext.h>
#include <array>
#include <cstring>
#include <cstdio>

template<class Entry>
static Entry lookup(const char* name) {
    return reinterpret_cast<Entry>(OSMesaGetProcAddress(name));
}

// Returns a bounded result that can also be recorded in a disposable app container.
const char* softwareFrame() {
    const int attributes[] = {OSMESA_FORMAT, OSMESA_RGBA, OSMESA_PROFILE,
        OSMESA_COMPAT_PROFILE, OSMESA_CONTEXT_MAJOR_VERSION, 2,
        OSMESA_CONTEXT_MINOR_VERSION, 0, 0};
    struct Owner {
        OSMesaContext context;
        ~Owner() { if (context) OSMesaDestroyContext(context); }
    } owner{OSMesaCreateContextAttribs(attributes, nullptr)};
    std::array<GLubyte, 16*16*4> pixels{};
    if (!owner.context || !OSMesaMakeCurrent(owner.context, pixels.data(), GL_UNSIGNED_BYTE, 16, 16))
        return "context-failed";
    auto renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    if (!renderer || !std::strstr(renderer, "softpipe")) return "unexpected-driver";

    auto createShader = lookup<PFNGLCREATESHADERPROC>("glCreateShader");
    auto shaderSource = lookup<PFNGLSHADERSOURCEPROC>("glShaderSource");
    auto compileShader = lookup<PFNGLCOMPILESHADERPROC>("glCompileShader");
    auto getShader = lookup<PFNGLGETSHADERIVPROC>("glGetShaderiv");
    auto createProgram = lookup<PFNGLCREATEPROGRAMPROC>("glCreateProgram");
    auto attach = lookup<PFNGLATTACHSHADERPROC>("glAttachShader");
    auto link = lookup<PFNGLLINKPROGRAMPROC>("glLinkProgram");
    auto getProgram = lookup<PFNGLGETPROGRAMIVPROC>("glGetProgramiv");
    auto use = lookup<PFNGLUSEPROGRAMPROC>("glUseProgram");
    if (!createShader || !shaderSource || !compileShader || !getShader || !createProgram ||
        !attach || !link || !getProgram || !use) return "missing-gl2-entry";
    GLuint program = createProgram();
    for (GLenum kind : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        const char* source = kind == GL_VERTEX_SHADER
            ? "#version 110\nvoid main(){gl_Position=gl_ModelViewProjectionMatrix*gl_Vertex;}"
            : "#version 110\nvoid main(){gl_FragColor=vec4(1.,0.,0.,1.);}";
        GLuint shader = createShader(kind);
        shaderSource(shader, 1, &source, nullptr);
        compileShader(shader);
        GLint ok;
        getShader(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) return "desktop-shader-failed";
        attach(program, shader);
    }
    link(program);
    GLint linked;
    getProgram(program, GL_LINK_STATUS, &linked);
    if (!linked) return "desktop-link-failed";
    use(program);
    glViewport(0, 0, 16, 16);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBegin(GL_TRIANGLES);
    glVertex2f(-1,-1);
    glVertex2f(1,-1);
    glVertex2f(-1,1);
    glEnd();
    glFinish();
    if (glGetError() != GL_NO_ERROR) return "draw-error";
    for (int y=0; y<16; ++y) {
        for (int x=0; x<16; ++x) {
            if (x+y == 15) continue;
            const bool red = x+y < 15;
            const size_t i = size_t(y*16+x)*4;
            if (pixels[i] != (red?255:0) || pixels[i+1] != 0 ||
                pixels[i+2] != (red?0:255) || pixels[i+3] != 255) return "wrong-pixels";
        }
    }
    return "passed";
}
#ifndef NEXIA_UWP_GL_PROBE
int main() {
    const char* result = softwareFrame();
    std::printf("OSMesa desktop GL2, softpipe, caller RGBA, 240 exact pixels: %s\n", result);
    return std::strcmp(result, "passed") != 0;
}
#endif
