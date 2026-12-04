// Isolated desktop-GL provider. Only a host-registered display DC can create a context.
#define NEXIA_GL_PROVIDER_BUILD
#include "nexia_gl_drawable.h"
#include <GL/osmesa.h>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string_view>
#include <vector>

namespace {
struct Drawable {
    uint32_t width, height;
    NexiaGlPresent present;
    void* user;
    std::vector<unsigned char> pixels;
    void* current = nullptr;
    bool presenting = false;
};
struct Context {
    OSMesaContext mesa;
    void* boundDC = nullptr;
    bool used = false; // GL objects might exist, or a different context shares this namespace.
    int version = 0;
};
std::map<void*, Drawable> displays;
std::map<void*, Context> contexts;
std::mutex lock;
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
    auto& ctx = contexts.at(current.context);
    auto& drawable = displays.at(ctx.boundDC);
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
        std::lock_guard<std::mutex> guard(lock);
        unbind(*this);
    }
}

struct ProcFeature { const char* name; int version; const char* extension; };
const ProcFeature catalog[] = {
#include "nexia_gl_procs.inc"
};

bool hasExtension(std::string_view extensions, std::string_view name) {
    size_t pos = 0;
    while ((pos = extensions.find(name, pos)) != std::string_view::npos) {
        const size_t end = pos + name.size();
        if ((!pos || extensions[pos-1] == ' ') && (end == extensions.size() || extensions[end] == ' ')) return true;
        pos = end;
    }
    return false;
}
} // namespace

extern "C" int NEXIA_GL_CALL NexiaGlRegisterDrawable(void* dc, uint32_t w, uint32_t h,
    NexiaGlPresent present, void* user) {
    if (!dc || !present || !w || !h || w > bufferLimit / 4 || h > bufferLimit / 4 / w) return 0;
    const size_t bytes = size_t(w) * h * 4;
    std::lock_guard<std::mutex> guard(lock);
    if (displays.count(dc) || allocated > totalLimit - bytes) return 0;
    try {
        displays.emplace(dc, Drawable{w, h, present, user, std::vector<unsigned char>(bytes)});
    } catch (const std::bad_alloc&) { return 0; }
    allocated += bytes;
    return 1;
}

extern "C" int NEXIA_GL_CALL NexiaGlUnregisterDrawable(void* dc) {
    std::lock_guard<std::mutex> guard(lock);
    auto it = displays.find(dc);
    if (it == displays.end() || it->second.current || it->second.presenting) return 0;
    allocated -= it->second.pixels.size();
    displays.erase(it);
    return 1;
}

extern "C" void* NEXIA_GL_CALL NexiaWglCreateContext(void* dc) {
    std::lock_guard<std::mutex> guard(lock);
    if (!displays.count(dc) || nextContext == (std::numeric_limits<uintptr_t>::max)()) return nullptr;
    auto mesa = newContext(nullptr);
    if (!mesa) return nullptr;
    void* id = reinterpret_cast<void*>(nextContext++);
    try {
        contexts.emplace(id, Context{mesa, nullptr, false, 0});
    } catch (const std::bad_alloc&) { OSMesaDestroyContext(mesa); return nullptr; }
    return id;
}

extern "C" int NEXIA_GL_CALL NexiaWglShareLists(void* src, void* dst) {
    std::lock_guard<std::mutex> guard(lock);
    auto from = contexts.find(src), to = contexts.find(dst);
    if (src == dst || from == contexts.end() || to == contexts.end() || to->second.used) return 0;
    // OSMesa establishes sharing when it creates the second context. Replacing a
    // never-used destination cannot discard guest GL state or sever an existing group.
    auto replacement = newContext(from->second.mesa);
    if (!replacement) return 0;
    OSMesaDestroyContext(to->second.mesa);
    to->second.mesa = replacement;
    from->second.used = to->second.used = true;
    return 1;
}

extern "C" int NEXIA_GL_CALL NexiaWglMakeCurrent(void* dc, void* id) {
    std::lock_guard<std::mutex> guard(lock);
    if (!id) return unbind(binding);
    auto ctx = contexts.find(id);
    auto draw = displays.find(dc);
    if (ctx != contexts.end() && binding.context == id && ctx->second.boundDC == dc) return 1;
    // WGL relinquishes the caller's old current context even when a switch fails.
    if (!unbind(binding)) return 0;
    if (ctx == contexts.end() || draw == displays.end() || draw->second.current ||
        ctx->second.boundDC || draw->second.presenting) return 0;
    auto& surface = draw->second;
    if (!OSMesaMakeCurrent(ctx->second.mesa, surface.pixels.data(), GL_UNSIGNED_BYTE,
                           static_cast<int>(surface.width), static_cast<int>(surface.height))) return 0;
    // Explicit lower-left origin, matching GL glReadPixels and the callback contract.
    OSMesaPixelStore(OSMESA_Y_UP, 1);
    ctx->second.used = true;
    ctx->second.boundDC = dc;
    surface.current = binding.context = id;
    if (!ctx->second.version) {
        const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        int major = 0, minor = 0;
        if (ver) {
            const char* end = ver + std::strlen(ver);
            auto first = std::from_chars(ver, end, major);
            if (first.ec == std::errc{} && first.ptr < end && *first.ptr == '.' &&
                std::from_chars(first.ptr + 1, end, minor).ec == std::errc{})
                ctx->second.version = 10 * major + minor;
        }
    }
    return 1;
}

extern "C" void* NEXIA_GL_CALL NexiaWglGetCurrentContext() { return binding.context; }
extern "C" void* NEXIA_GL_CALL NexiaWglGetCurrentDC() {
    if (!binding.context) return nullptr;
    std::lock_guard<std::mutex> guard(lock);
    return contexts.at(binding.context).boundDC;
}

extern "C" int NEXIA_GL_CALL NexiaWglDeleteContext(void* id) {
    std::lock_guard<std::mutex> guard(lock);
    auto it = contexts.find(id);
    if (it == contexts.end()) return 0;
    if (it->second.boundDC && (binding.context != id || !unbind(binding))) return 0;
    OSMesaDestroyContext(it->second.mesa);
    contexts.erase(it);
    return 1;
}

extern "C" OSMESAproc NEXIA_GL_CALL NexiaWglGetProcAddress(const char* name) {
    if (!binding.context || !name || !*name) return nullptr;
    std::lock_guard<std::mutex> guard(lock);
    auto it = std::lower_bound(std::begin(catalog), std::end(catalog), name,
        [](const ProcFeature& entry, const char* target) { return std::strcmp(entry.name, target) < 0; });
    auto& ctx = contexts.at(binding.context);
    for (; it != std::end(catalog) && !std::strcmp(it->name, name); ++it) {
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
    std::unique_lock<std::mutex> guard(lock);
    auto it = displays.find(dc);
    if (it == displays.end() || !binding.context || it->second.current != binding.context || it->second.presenting) return 0;
    auto& draw = it->second;
    draw.presenting = true;
    guard.unlock();
    glFinish();
    const int success = draw.present(draw.user, draw.pixels.data(), draw.pixels.size(), draw.width, draw.height,
                                     draw.width * 4, NEXIA_GL_BOTTOM_UP);
    guard.lock();
    draw.presenting = false;
    return success != 0;
}
