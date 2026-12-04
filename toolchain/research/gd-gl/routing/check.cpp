#include "api.h"
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
void require(bool value, const char* msg) {
    if (!value) {
        std::fprintf(stderr, "%s (Windows error %lu)\n", msg, GetLastError());
        std::exit(1);
    }
}
HMODULE loadFrom(const std::string& dir, const char* name) {
    const auto path = dir + "\\" + name;
    char full[MAX_PATH]{};
    const DWORD count = GetFullPathNameA(path.c_str(), MAX_PATH, full, nullptr);
    require(count && count < MAX_PATH, "resolve fixture path");
    HMODULE module = LoadLibraryExA(full, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) std::fprintf(stderr, "could not load %s\n", full);
    require(module != nullptr, "load source-built fixture");
    return module;
}
struct Client {
    HMODULE module;
    Create create;
    MakeCurrent bind;
    Destroy destroy;
    Version version;
    Resolve resolve;
    explicit Client(HMODULE m) : module(m), create(symbol<Create>(m, "ClientCreate")),
        bind(symbol<MakeCurrent>(m, "ClientBind")), destroy(symbol<Destroy>(m, "ClientDestroy")),
        version(symbol<Version>(m, "ClientVersion")), resolve(symbol<Resolve>(m, "ClientResolve")) {
        require(create && bind && destroy && version && resolve, "ordinary client imports");
    }
};
void collision(const std::string& dir, const char* firstDir, const char* otherDir) {
    int dc = 0;
    auto first = loadFrom(firstDir, "nx_route_api.dll");
    HMODULE pinned = nullptr;
    require(GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                              reinterpret_cast<const char*>(first), &pinned) && pinned == first,
            "pin first module, as the guest loader does for static imports");
    Client oldClient(loadFrom(dir, "nx_route_first.dll"));
    require(!oldClient.create(&dc), "first client bound to original probe");

    auto other = loadFrom(otherDir, "nx_route_api.dll");
    require(other != first, "load second copy under its full path");
    auto selected = symbol<Create>(other, "wglCreateContext");
    require(selected && selected(&dc) == &dc, "alternate provider callable via full-path handle");
    require(!oldClient.create(&dc), "existing imported call must remain bound to original probe");
    Client next(loadFrom(dir, "nx_route_next.dll"));
    const bool pickedOther = next.create(&dc) == &dc;
    std::printf("Two handles exist. Explicit provider works, existing client still calls probe. "
                "New client's static import chose %s.\n", pickedOther ? "provider" : "probe");
}
void sessions(const std::string& dir, const char* frontDir) {
    int firstDC = 0, secondDC = 0;
    auto front = loadFrom(frontDir, "nx_route_api.dll");
    Client first(loadFrom(dir, "nx_route_first.dll"));
    auto begin = symbol<Begin>(front, "BeginFixtureSession");
    auto end = symbol<End>(front, "EndFixtureSession");
    require(begin && end, "single front door loaded");
    require(!first.create(&firstDC) && !first.version(glVersion) && !first.resolve(extName),
            "default is unavailable through normal imports");

    require(!begin(first.module, &firstDC), "incomplete provider rejected");
    auto backend = loadFrom(dir, "nx_route_backend.dll");
    require(!begin(backend, nullptr) && begin(backend, &firstDC), "opt in with authorized DC");
    require(!begin(backend, &secondDC) && !first.create(&secondDC), "another title cannot replace active DC");
    auto ctx = first.create(&firstDC);
    require(ctx && !first.version(glVersion) && !first.resolve(extName), "create alone provides no current context");
    require(first.bind(&firstDC, ctx) && first.version(glVersion), "normal imports use current opted-in backend");
    auto ext = reinterpret_cast<Extension>(first.resolve(extName));
    require(!first.resolve("unknown") && ext && ext() == 37, "allowlisted extension is callable");
    require(!end() && !first.destroy(ctx), "active session cannot be removed under a caller");
    require(first.bind(nullptr, nullptr) && !ext() && first.destroy(ctx) && end(), "release and retire first session");
    Client second(loadFrom(dir, "nx_route_next.dll"));
    require(!first.create(&firstDC) && !second.create(&secondDC) && !second.version(glVersion) && !ext(),
            "old and new clients return to unavailable, including cached extension addresses");
    require(begin(backend, &secondDC), "next opted-in title can use the same front door");
    require(!first.create(&firstDC) && !ext() && !second.version(glVersion), "old generation cannot execute");
    auto nextCtx = second.create(&secondDC);
    require(nextCtx && second.bind(&secondDC, nextCtx) && second.version(glVersion), "next title opted in");
    require(second.bind(nullptr, nullptr) && second.destroy(nextCtx) && end(), "release and retire second session");
    require(!ext(), "cached address remains safely callable after teardown");
    std::puts("Single module kept default, opt-in, default and second opt-in sessions isolated in fixture.");
}
}

int main(int argc, char** argv) {
    require(argc == 5, "expected mode and probe, other, front directories");
    char self[MAX_PATH]{};
    auto length = GetModuleFileNameA(nullptr, self, MAX_PATH);
    require(length && length < MAX_PATH, "read executable path");
    std::string dir(self, length);
    dir.erase(dir.find_last_of("\\/"));
    if (std::strcmp(argv[1], "collision") == 0) collision(dir, argv[2], argv[3]);
    else if (std::strcmp(argv[1], "sessions") == 0) sessions(dir, argv[4]);
    else require(false, "unknown test mode");
}
