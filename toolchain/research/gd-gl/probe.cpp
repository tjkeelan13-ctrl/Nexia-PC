// Synthetic graphics probe. No game assets, shaders or guest code.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
void require(bool ok, const char* operation) {
    if (!ok) throw std::runtime_error(operation);
}

GLuint shader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    require(shader != 0, "create shader");
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        glDeleteShader(shader);
        throw std::runtime_error("compile shader");
    }
    return shader;
}

void draw(bool desktopGL) {
    const char* vertex = desktopGL
        ? "#version 110\nattribute vec2 pos; void main(){gl_Position=vec4(pos,0.,1.);}"
        : "#version 100\nattribute vec2 pos; void main(){gl_Position=vec4(pos,0.,1.);}";
    const char* fragment = desktopGL
        ? "#version 110\nvoid main(){gl_FragColor=vec4(1.,0.,0.,1.);}"
        : "#version 100\nprecision mediump float; void main(){gl_FragColor=vec4(1.,0.,0.,1.);}";
    GLuint program = glCreateProgram();
    require(program != 0, "create program");
    GLuint vs = shader(GL_VERTEX_SHADER, vertex);
    GLuint fs = shader(GL_FRAGMENT_SHADER, fragment);
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glBindAttribLocation(program, 0, "pos");
    glLinkProgram(program);
    GLint linked;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    require(linked, "link program");
    glDeleteShader(vs);
    glDeleteShader(fs);

    constexpr int size = 16;
    constexpr GLfloat vertices[] = {-1,-1, 1,-1, -1,1};
    glViewport(0,0,size,size);
    glClearColor(0,0,1,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program);
    GLuint buffer;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    std::array<unsigned char, size * size * 4> pixels{};
    glReadPixels(0, 0, size, size, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    require(glGetError() == GL_NO_ERROR, "GL draw/readback");
    // Skip the diagonal boundary, where the sample position may differ.
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            if (x + y == size - 1) continue;
            bool red = x + y < size - 1;
            size_t p = static_cast<size_t>((y * size + x) * 4);
            require(pixels[p] == (red ? 255 : 0) && pixels[p+1] == 0 &&
                    pixels[p+2] == (red ? 0 : 255) && pixels[p+3] == 255, "pixel mismatch");
        }
    }
    glDeleteBuffers(1, &buffer);
    glDeleteProgram(program);
}

int run(const char* mode) {
    const bool desktopGL = std::strcmp(mode, "mesa-gl") == 0;
    const bool mesa = desktopGL || std::strcmp(mode, "mesa-es") == 0;
    const bool warp = std::strcmp(mode, "angle-warp") == 0;
    require(mesa || warp, "unknown probe backend");
    EGLDisplay display;
    if (mesa) {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    } else {
        // Public EGL_ANGLE_platform_angle enum values. No renderer is installed by the probe.
        constexpr EGLint platformANGLE = 0x3202, type = 0x3203, d3d11 = 0x3208;
        constexpr EGLint deviceType = 0x3209, warpDevice = 0x320B;
        EGLint args[] = {type, d3d11, deviceType, warpDevice, EGL_NONE};
        auto platform = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
        require(platform != nullptr, "EGL_ANGLE_platform_angle");
        display = platform(platformANGLE, EGL_DEFAULT_DISPLAY, args);
    }
    require(display != EGL_NO_DISPLAY && eglInitialize(display, nullptr, nullptr), "initialize EGL display");
    if (!mesa) {
        bool desktop = eglBindAPI(EGL_OPENGL_API) == EGL_TRUE;
        std::printf("Desktop EGL API selection on ANGLE: %s\n", desktop ? "accepted" : "unavailable");
        (void)eglGetError();
    }
    require(eglBindAPI(desktopGL ? EGL_OPENGL_API : EGL_OPENGL_ES_API), "bind EGL API");
    EGLint configAttrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
        desktopGL ? EGL_OPENGL_BIT : EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig cfg;
    EGLint count = 0;
    require(eglChooseConfig(display, configAttrs, &cfg, 1, &count) && count == 1, "choose pbuffer config");
    EGLint ctxAttrs[] = {desktopGL ? EGL_NONE : EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext context = eglCreateContext(display, cfg, EGL_NO_CONTEXT, ctxAttrs);
    EGLint surfaceAttrs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(display, cfg, surfaceAttrs);
    require(context != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE &&
            eglMakeCurrent(display, surface, surface, context), "make context current");
    const auto version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    require(version != nullptr && (std::strncmp(version, "OpenGL ES ", 10) != 0) == desktopGL, "client API type");
    if (!desktopGL) {
        GLuint sample = glCreateShader(GL_VERTEX_SHADER);
        require(sample != 0, "create desktop shader compatibility check");
        const char* desktopSource = "#version 110\nattribute vec2 pos; void main(){gl_Position=vec4(pos,0.,1.);}";
        glShaderSource(sample, 1, &desktopSource, nullptr);
        glCompileShader(sample);
        GLint accepted = GL_FALSE;
        glGetShaderiv(sample, GL_COMPILE_STATUS, &accepted);
        glDeleteShader(sample);
        std::printf("GLSL 1.10 vertex shader on ES context: %s\n", accepted ? "accepted" : "rejected");
    }
    draw(desktopGL);
    require(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT), "release current context");
    require(eglDestroyContext(display, context) && eglDestroySurface(display, surface) && eglTerminate(display), "release EGL resources");
    std::printf("PASS %s: shader triangle, 240 exact RGBA pixels on 16x16 pbuffer.\n", mode);
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "expected mesa-gl, mesa-es or angle-warp");
        return run(argv[1]);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL %s (EGL 0x%04x)\n", e.what(), eglGetError());
        return 1;
    }
}
