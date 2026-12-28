// Isolated desktop-GL provider. Only a host-registered display DC can create a context.
#define NEXIA_GL_PROVIDER_BUILD
#include "nexia_gl_drawable.h"
#include <GL/osmesa.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <mutex>
#endif

namespace {
// Store SDKs exclude desktop CRT environment/shell functions. Use only the
// app-available C runtime and synchronization primitives in the provider DLL.
#ifdef _WIN32
SRWLOCK registryLock = SRWLOCK_INIT;
struct Guard {
    Guard() { AcquireSRWLockExclusive(&registryLock); }
    ~Guard() { ReleaseSRWLockExclusive(&registryLock); }
};
#else
std::mutex registryLock;
struct Guard {
    std::lock_guard<std::mutex> held{registryLock};
};
#endif
struct Drawable {
    Drawable* next;
    void* id;
    uint32_t width, height;
    NexiaGlPresent present;
    void* user;
    unsigned char* pixels;
    size_t bytes;
    void* current;
    bool presenting;
};
struct Context {
    Context* next;
    void* id;
    OSMesaContext mesa;
    void* boundDC;
    bool used;
    int version;
};

// Expected live set is a handful of windows/contexts. Callers own the lock.
// Opaque IDs survive thread handoff; stale context handles cannot alias new IDs.
template<class T> struct Registry {
    T* head = nullptr;
    T* find(void* id) const {
        for (T* n = head; n; n = n->next) if (n->id == id) return n;
        return nullptr;
    }
    T* add(void* id) {
        T* n;
        try { n = new T{}; } catch (...) { return nullptr; }
        n->id = id;
        n->next = head;
        head = n;
        return n;
    }
    void erase(T* n) {
        T** link = &head;
        while (*link != n) link = &(*link)->next;
        *link = n->next;
        delete n;
    }
};
Registry<Drawable> displays;
Registry<Context> contexts;
uintptr_t nextContext = 1;
size_t allocated = 0;
constexpr size_t bufferLimit = 64u * 1024 * 1024;
constexpr size_t totalLimit = 4 * bufferLimit;

struct ThreadBinding {
    void* context = nullptr;
    ~ThreadBinding();
};
thread_local ThreadBinding binding;

OSMesaContext newContext(OSMesaContext shared) {
    const int attribs[] = {OSMESA_FORMAT, OSMESA_RGBA, OSMESA_PROFILE, OSMESA_COMPAT_PROFILE,
        OSMESA_CONTEXT_MAJOR_VERSION, 2, OSMESA_CONTEXT_MINOR_VERSION, 0,
        OSMESA_DEPTH_BITS, 24, OSMESA_STENCIL_BITS, 8, 0};
    return OSMesaCreateContextAttribs(attribs, shared);
}

// The same lock protects drawable/context ownership, including when a guest moves
// a context between threads. Caller must own the old context; GL can flush into
// its previous, still-live buffer during unbind.
bool unbind(ThreadBinding& current) {
    if (!current.context) return true;
    auto& ctx = *contexts.find(current.context);
    auto& drawable = *displays.find(ctx.boundDC);
    if (drawable.presenting) return false;
    glFinish();
    if (!OSMesaMakeCurrent(nullptr, nullptr, GL_UNSIGNED_BYTE, 0, 0)) return false;
    drawable.current = nullptr;
    ctx.boundDC = nullptr;
    current.context = nullptr;
    return true;
}
ThreadBinding::~ThreadBinding() {
    if (context) {
        Guard guard;
        unbind(*this);
    }
}

struct ProcFeature { const char* name; int version; const char* extension; };
const ProcFeature catalog[] = {
#include "nexia_gl_procs.inc"
};

bool hasExtension(const char* list, const char* name) {
    const size_t size = strlen(name);
    const char* pos = list;
    while ((pos = strstr(pos, name)) != nullptr) {
        if ((pos == list || pos[-1] == ' ') && (!pos[size] || pos[size] == ' ')) return true;
        pos += size;
    }
    return false;
}

// WGL loaders query the platform extension string as soon as the probe
// context is current. GL_EXTENSIONS is a different namespace. Do not claim
// accelerated pixel formats, context profiles or swap control we cannot offer.
constexpr char wglExtensions[] = "WGL_ARB_extensions_string WGL_EXT_extensions_string";
const char* NEXIA_GL_CALL extensionsEXT() {
    return binding.context ? wglExtensions : nullptr;
}
const char* NEXIA_GL_CALL extensionsARB(void* dc) {
    if (!binding.context || !dc) return nullptr;
    Guard guard;
    auto ctx = contexts.find(binding.context);
    return ctx && ctx->boundDC == dc ? wglExtensions : nullptr;
}
} // namespace

extern "C" int NEXIA_GL_CALL NexiaGlRegisterDrawable(void* dc, uint32_t w, uint32_t h,
    NexiaGlPresent present, void* user) {
    if (!dc || !present || !w || !h || w > bufferLimit / 4 || h > bufferLimit / 4 / w) return 0;
    const size_t bytes = size_t(w) * h * 4;
    Guard guard;
    if (displays.find(dc) || allocated > totalLimit - bytes) return 0;
    Drawable* draw = displays.add(dc);
    if (!draw) return 0;
    draw->pixels = static_cast<unsigned char*>(calloc(bytes, 1));
    if (!draw->pixels) { displays.erase(draw); return 0; }
    draw->width = w;
    draw->height = h;
    draw->present = present;
    draw->user = user;
    draw->bytes = bytes;
    allocated += bytes;
    return 1;
}

extern "C" int NEXIA_GL_CALL NexiaGlUnregisterDrawable(void* dc) {
    Guard guard;
    auto it = displays.find(dc);
    if (!it || it->current || it->presenting) return 0;
    allocated -= it->bytes;
    free(it->pixels);
    displays.erase(it);
    return 1;
}

extern "C" void* NEXIA_GL_CALL NexiaWglCreateContext(void* dc) {
    Guard guard;
    if (!displays.find(dc) || nextContext == UINTPTR_MAX) return nullptr;
    auto mesa = newContext(nullptr);
    if (!mesa) return nullptr;
    void* id = reinterpret_cast<void*>(nextContext++);
    Context* ctx = contexts.add(id);
    if (!ctx) { OSMesaDestroyContext(mesa); return nullptr; }
    ctx->mesa = mesa;
    return id;
}

extern "C" int NEXIA_GL_CALL NexiaWglShareLists(void* src, void* dst) {
    Guard guard;
    auto from = contexts.find(src), to = contexts.find(dst);
    if (src == dst || !from || !to || to->used) return 0;
    // OSMesa establishes sharing when it creates the second context. Replacing a
    // never-used destination cannot discard guest GL state or sever an existing group.
    auto replacement = newContext(from->mesa);
    if (!replacement) return 0;
    OSMesaDestroyContext(to->mesa);
    to->mesa = replacement;
    from->used = to->used = true;
    return 1;
}

extern "C" int NEXIA_GL_CALL NexiaWglMakeCurrent(void* dc, void* id) {
    Guard guard;
    if (!id) return unbind(binding);
    auto ctx = contexts.find(id);
    auto draw = displays.find(dc);
    if (ctx && binding.context == id && ctx->boundDC == dc) return 1;
    // WGL relinquishes the caller's old current context even when a switch fails.
    if (!unbind(binding)) return 0;
    if (!ctx || !draw || draw->current ||
        ctx->boundDC || draw->presenting) return 0;
    auto& surface = *draw;
    if (!OSMesaMakeCurrent(ctx->mesa, surface.pixels, GL_UNSIGNED_BYTE,
                           static_cast<int>(surface.width), static_cast<int>(surface.height))) return 0;
    // Explicit lower-left origin, matching GL glReadPixels and the callback contract.
    OSMesaPixelStore(OSMESA_Y_UP, 1);
    ctx->used = true;
    ctx->boundDC = dc;
    surface.current = binding.context = id;
    if (!ctx->version) {
        const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        // Desktop GL_VERSION begins with major.minor. All currently defined
        // GL versions 1.x through 4.x fit this feature-table encoding.
        if (ver && ver[0] >= '1' && ver[0] <= '9' && ver[1] == '.' && ver[2] >= '0' && ver[2] <= '9')
            ctx->version = 10 * (ver[0]-'0') + ver[2]-'0';
    }
    return 1;
}

extern "C" void* NEXIA_GL_CALL NexiaWglGetCurrentContext() { return binding.context; }
extern "C" void* NEXIA_GL_CALL NexiaWglGetCurrentDC() {
    if (!binding.context) return nullptr;
    Guard guard;
    return contexts.find(binding.context)->boundDC;
}

extern "C" int NEXIA_GL_CALL NexiaWglDeleteContext(void* id) {
    Guard guard;
    auto it = contexts.find(id);
    if (!it) return 0;
    if (it->boundDC && (binding.context != id || !unbind(binding))) return 0;
    OSMesaDestroyContext(it->mesa);
    contexts.erase(it);
    return 1;
}

extern "C" OSMESAproc NEXIA_GL_CALL NexiaWglGetProcAddress(const char* name) {
    if (!binding.context || !name || !*name) return nullptr;
    if (!strcmp(name, "wglGetExtensionsStringEXT")) return reinterpret_cast<OSMESAproc>(extensionsEXT);
    if (!strcmp(name, "wglGetExtensionsStringARB")) return reinterpret_cast<OSMESAproc>(extensionsARB);
    Guard guard;
    const size_t count = sizeof(catalog)/sizeof(catalog[0]);
    size_t lo = 0, hi = count;
    while (lo < hi) {
        const size_t mid = lo + (hi-lo)/2;
        if (strcmp(catalog[mid].name, name) < 0) lo = mid + 1;
        else hi = mid;
    }
    auto& ctx = *contexts.find(binding.context);
    for (auto* it = catalog+lo; it != catalog+count && !strcmp(it->name, name); ++it) {
        if (it->version) {
            if (it->version > ctx.version) continue;
        } else {
            auto list = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
            if (!list || !hasExtension(list, it->extension)) continue;
        }
        return OSMesaGetProcAddress(name);
    }
    return nullptr;
}

extern "C" int NEXIA_GL_CALL NexiaGlSwapBuffers(void* dc) {
    Drawable* draw;
    {
        Guard guard;
        draw = displays.find(dc);
        if (!draw || !binding.context || draw->current != binding.context || draw->presenting) return 0;
        draw->presenting = true;
    }
    glFinish();
    int success = 0;
    try {
        success = draw->present(draw->user, draw->pixels, draw->bytes, draw->width, draw->height,
                                draw->width * 4, NEXIA_GL_BOTTOM_UP);
    } catch (...) { /* Foreign host callback failed. Release its lease. */ }
    Guard guard;
    draw->presenting = false;
    return success != 0;
}
