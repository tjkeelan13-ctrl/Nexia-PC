#include "native_drawable.h"
#include <GLFW/glfw3.h>
#include <array>
#include <cstdio>

static constexpr wchar_t backingClass[] = L"NexiaWglProbeSurface";
static NativeDrawable drawable;
static HWND backing;
static bool exposeBacking;
enum class Formats { Empty, GenericSoftwareOnly, Native };
static Formats formats = Formats::Empty;
static int acquired, counted, described, selected, swapped, released;
static int glfwError;

extern "C" HDC WINAPI ProbeGetDC(HWND guest) {
    HDC dc = drawable.acquire(guest, exposeBacking ? backing : nullptr);
    if (dc) ++acquired;
    return dc;
}
extern "C" int WINAPI ProbeReleaseDC(HWND guest, HDC dc) {
    const int result = drawable.release(guest, dc);
    if (result) ++released;
    return result;
}
extern "C" int WINAPI ProbeDescribePixelFormat(HDC dc, int format, UINT size, PIXELFORMATDESCRIPTOR* out) {
    if (!out) ++counted;
    if (formats == Formats::Empty) return 0;
    const int result = drawable.describe(dc, format, size, out);
    if (result && out) {
        ++described;
        // Negative control for GLFW's treatment of the Windows generic
        // software flags, even when window and OpenGL bits are present.
        if (formats == Formats::GenericSoftwareOnly) {
            out->dwFlags |= PFD_GENERIC_FORMAT;
            out->dwFlags &= ~PFD_GENERIC_ACCELERATED;
        }
    }
    return result;
}
extern "C" BOOL WINAPI ProbeSetPixelFormat(HDC dc, int format, const PIXELFORMATDESCRIPTOR* pfd) {
    BOOL ok = drawable.select(dc, format, pfd);
    if (ok && GetPixelFormat(dc) == format) ++selected;
    return ok;
}
extern "C" BOOL WINAPI ProbeSwapBuffers(HDC dc) {
    BOOL ok = drawable.present(dc);
    if (ok) ++swapped;
    return ok;
}

int main() {
    glfwSetErrorCallback([](int code, const char*) { glfwError = code; });
    if (!glfwInit()) { std::puts("GLFW initialization failed"); return 1; }
    WNDCLASSW wc{};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = backingClass;
    if (!RegisterClassW(&wc)) return 2;
    backing = CreateWindowExW(0, backingClass, L"", WS_POPUP, 0, 0, 64, 64,
                              nullptr, nullptr, wc.hInstance, nullptr);
    if (!backing) return 3;

    glfwWindowHint(GLFW_VISIBLE, GL_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    glfwWindowHint(GLFW_DOUBLEBUFFER, GL_TRUE);
    const auto create = [] { return glfwCreateWindow(64, 64, "probe", nullptr, nullptr); };

    if (create() || glfwError != GLFW_PLATFORM_ERROR || acquired || counted) return 4;
    exposeBacking = true;
    glfwError = 0;
    if (create() || glfwError != GLFW_API_UNAVAILABLE || acquired != 1 || counted != 1 ||
        described || selected || released != 1) return 5;

    // Foreign IDs, a generic screen DC and a stale lease must not set formats on this window.
    HDC screen = GetDC(nullptr);
    const bool rejected = screen && !drawable.owns(screen) && !drawable.describe(screen, 1, 0, nullptr) &&
                          !drawable.select(screen, 1, nullptr) && !drawable.present(screen);
    if (screen) ReleaseDC(nullptr, screen);
    if (!rejected) return 6;

    formats = Formats::GenericSoftwareOnly;
    glfwError = 0;
    if (create() || glfwError != GLFW_API_UNAVAILABLE || !described || selected ||
        acquired != released) return 11;

    formats = Formats::Native;
    GLFWwindow* window = create();
    if (!window) { std::printf("GLFW create failed: %x\n", glfwError); return 7; }
    glfwMakeContextCurrent(window);
    HDC dc = wglGetCurrentDC();
    if (!drawable.owns(dc) || drawable.release(nullptr, dc) || !wglGetCurrentContext() ||
        !glGetString(GL_VERSION) || described == 0 || selected == 0) return 8;

    // Both red and green pixels must come back from GL's back buffer before swap.
    glDrawBuffer(GL_BACK);
    glReadBuffer(GL_BACK);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 1, 1);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    std::array<unsigned char, 8> pixels{};
    glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (glGetError() != GL_NO_ERROR || pixels[0] != 255 || pixels[1] || pixels[2] ||
        pixels[4] || pixels[5] != 255 || pixels[6]) return 9;
    const int beforeSwap = swapped;
    glfwSwapBuffers(window);
    glfwDestroyWindow(window);
    if (swapped != beforeSwap + 1 || released != acquired || drawable.owns(dc) || drawable.present(dc)) {
        std::printf("swap=%d, release=%d, acquire=%d, stale=%d\n", swapped, released, acquired, drawable.owns(dc));
        return 10;
    }
    glfwTerminate();
    DestroyWindow(backing);
    UnregisterClassW(backingClass, wc.hInstance);
    std::puts("GLFW 3.1.2: unavailable DC, empty and generic-only format tables rejected; real window DC, two GL pixels, swap and release passed");
}
