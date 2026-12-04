// A routing fixture, deliberately limited to a single current context. The
// fixture host owns the backend module for the duration of its test. Production
// would also need context teardown, drawable ownership, and an approved backend.
#include "api.h"
#include <cstdint>
#include <limits>

namespace {
SRWLOCK lock = SRWLOCK_INIT;
struct Read {
    Read() { AcquireSRWLockShared(&lock); }
    ~Read() { ReleaseSRWLockShared(&lock); }
};
struct Write {
    Write() { AcquireSRWLockExclusive(&lock); }
    ~Write() { ReleaseSRWLockExclusive(&lock); }
};
std::uint64_t generation = 0;
thread_local std::uint64_t threadGeneration = 0;
void* drawable = nullptr;
void* context = nullptr;
DWORD owner = 0;
Create create = nullptr;
MakeCurrent bind = nullptr;
Destroy destroy = nullptr;
Version version = nullptr;
Resolve resolve = nullptr;
bool current() { return owner == GetCurrentThreadId() && generation == threadGeneration; }
unsigned WINAPI dispatchExtension() {
    Read guard;
    auto extension = current() ? reinterpret_cast<Extension>(resolve(extName)) : nullptr;
    return extension ? extension() : 0;
}
}

extern "C" __declspec(dllexport) BOOL WINAPI BeginFixtureSession(HMODULE module, void* dc) {
    Write guard;
    if (drawable || !dc || generation == std::numeric_limits<std::uint64_t>::max())
        return FALSE;
    auto candidateCreate = symbol<Create>(module, "wglCreateContext");
    auto candidateBind = symbol<MakeCurrent>(module, "wglMakeCurrent");
    auto candidateDestroy = symbol<Destroy>(module, "wglDeleteContext");
    auto candidateVersion = symbol<Version>(module, "glGetString");
    auto lookup = symbol<Resolve>(module, "wglGetProcAddress");
    if (!candidateCreate || !candidateBind || !candidateDestroy || !candidateVersion || !lookup) return FALSE;
    ++generation;
    create = candidateCreate;
    version = candidateVersion;
    bind = candidateBind;
    destroy = candidateDestroy;
    resolve = lookup;
    drawable = dc;
    return TRUE;
}
extern "C" __declspec(dllexport) BOOL WINAPI EndFixtureSession() {
    Write guard;
    if (context) return FALSE;
    drawable = nullptr;
    create = nullptr;
    version = nullptr;
    bind = nullptr;
    destroy = nullptr;
    resolve = nullptr;
    return TRUE;
}
extern "C" __declspec(dllexport) void* WINAPI wglCreateContext(void* dc) {
    Write guard;
    if (!drawable || dc != drawable || context) return nullptr;
    context = create(dc);
    return context;
}
extern "C" __declspec(dllexport) BOOL WINAPI wglMakeCurrent(void* dc, void* ctx) {
    Write guard;
    const auto tid = GetCurrentThreadId();
    if (!drawable || (owner && owner != tid)) return FALSE;
    if (dc || ctx) {
        if (dc != drawable || !ctx || ctx != context || !bind(dc, ctx)) return FALSE;
        owner = tid;
        threadGeneration = generation;
    } else {
        if (!bind(nullptr, nullptr)) return FALSE;
        owner = 0;
        threadGeneration = 0;
    }
    return TRUE;
}
extern "C" __declspec(dllexport) BOOL WINAPI wglDeleteContext(void* ctx) {
    Write guard;
    if (!ctx || ctx != context || owner || !destroy(ctx)) return FALSE;
    context = nullptr;
    return TRUE;
}
extern "C" __declspec(dllexport) const unsigned char* WINAPI glGetString(unsigned name) {
    Read guard;
    return current() ? version(name) : nullptr;
}
extern "C" __declspec(dllexport) FARPROC WINAPI wglGetProcAddress(const char* name) {
    Read guard;
    if (!current() || !name || std::strcmp(name, extName) != 0 || !resolve(name)) return nullptr;
    // A cached extension address must remain gated even after the title exits.
    return reinterpret_cast<FARPROC>(&dispatchExtension);
}
