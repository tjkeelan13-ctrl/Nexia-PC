// This consumer links only to our generated core import library. OSMesa's three
// management functions are looked up dynamically so its import lib cannot satisfy
// the consumer's glClear, glGetString or glReadPixels references accidentally.
#include <windows.h>
#include <GL/osmesa.h>
#include <array>
#include <cstdio>

struct Export {
    const char* name;
    WORD ordinal;
};
static constexpr Export exports[] = {
#include "core_names.inc"
};

int main()
{
    static_assert(sizeof(void*) == 8 && sizeof(exports) / sizeof(*exports) == 336);
    HMODULE guest = GetModuleHandleW(L"nexiaglabi.dll");
    HMODULE mesa = GetModuleHandleW(L"osmesa.dll");
    if (!guest || !mesa || guest == mesa) return 1;
    for (const auto& entry : exports) {
        auto byName = GetProcAddress(guest, entry.name);
        // Some Windows linkers implement imports using jump thunks. The name
        // and ordinal must identify the same provider function in either case.
        if (!byName || !GetProcAddress(mesa, entry.name) ||
            GetProcAddress(guest, MAKEINTRESOURCEA(entry.ordinal)) != byName) {
            std::fprintf(stderr, "Failed import: %s @%u\n", entry.name, entry.ordinal);
            return 2;
        }
    }
    if (GetProcAddress(guest, "glCreateShader") || GetProcAddress(guest, "OSMesaMakeCurrent") ||
        GetProcAddress(guest, "glNexiaUnknown") || glGetString(GL_VERSION) != nullptr) return 3;

    const auto create = reinterpret_cast<decltype(&OSMesaCreateContextAttribs)>(
        GetProcAddress(mesa, "OSMesaCreateContextAttribs"));
    const auto makeCurrent = reinterpret_cast<decltype(&OSMesaMakeCurrent)>(
        GetProcAddress(mesa, "OSMesaMakeCurrent"));
    const auto destroy = reinterpret_cast<decltype(&OSMesaDestroyContext)>(
        GetProcAddress(mesa, "OSMesaDestroyContext"));
    if (!create || !makeCurrent || !destroy) return 4;
    const int attributes[] = { OSMESA_FORMAT, OSMESA_RGBA, OSMESA_PROFILE, OSMESA_COMPAT_PROFILE,
                               OSMESA_CONTEXT_MAJOR_VERSION, 2, OSMESA_CONTEXT_MINOR_VERSION, 0, 0 };
    std::array<GLubyte, 8> target{};
    OSMesaContext context = create(attributes, nullptr);
    if (!context) return 5;
    bool ok = false;
    if (makeCurrent(context, target.data(), GL_UNSIGNED_BYTE, 2, 1) && glGetString(GL_VERSION)) {
        glClearColor(0, 1, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        glScissor(1, 0, 1, 1);
        glClearColor(0, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        std::array<GLubyte, 8> read{};
        glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, read.data());
        glFinish();
        const std::array<GLubyte, 8> expected{0, 255, 0, 255, 0, 0, 255, 255};
        ok = glGetError() == GL_NO_ERROR && read == expected && target == expected;
    }
    destroy(context);
    if (!ok) return 6;
    std::puts("336 provider imports resolved by name and ordinal; static calls drew two exact RGBA pixels.");
    return 0;
}
