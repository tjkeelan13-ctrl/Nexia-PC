// Resolve the real bridge's late-bound directory against a local test session.
#include <cassert>
#include <cstdint>
#include <cstring>

#define __declspec(x)
using AppId_t = uint32_t;
static int g_gh_engine_state = 0;
static uint64_t g_gh_real_steamid = 0;
enum { GH_SC_GetISteamMatchmakingServers = 11 };
static void* directory;
static void* gh_sc_get_iface(int slot, const char* version, bool useUser) {
    assert(slot == 11 && useUser && std::strcmp(version, "SteamMatchMakingServers002") == 0);
    return directory;
}
template<typename R, typename... Args>
static R gh_vcall(void* object, int slot, R empty, Args... args) {
    if (!object) return empty;
    using Call = R(*)(void*, Args...);
    return reinterpret_cast<Call>((*static_cast<void***>(object))[slot])(object, args...);
}
template<typename... Args>
static void gh_vcallv(void* object, int slot, Args... args) {
    if (object) reinterpret_cast<void(*)(void*, Args...)>((*static_cast<void***>(object))[slot])(object, args...);
}
#include "../corpus/shims/gh_steam_server_browser.h"

int main() {
    assert(gh_is_server_directory("SteamMatchMakingServers002"));
    assert(!gh_is_server_directory(nullptr) && !gh_is_server_directory("SteamMatchMaking009"));
    void* early = SteamAPI_SteamMatchmakingServers_v002();
    assert(early && !SteamAPI_ISteamMatchmakingServers_RequestInternetServerList(early, 4000, nullptr, 0, nullptr));
    int listener = 0;
    void* methods[17]{};
    methods[0] = reinterpret_cast<void*>(+[](void* self, AppId_t app, void** filters, uint32_t count, void* callback) -> void* {
        assert(self == directory && app == 4000 && !filters && count == 0);
        return callback;
    });
    void** table = methods;
    directory = &table;
    g_gh_engine_state = 2;
    assert(!SteamAPI_ISteamMatchmakingServers_RequestInternetServerList(early, 4000, nullptr, 0, &listener));
    g_gh_real_steamid = 1;
    assert(SteamAPI_SteamMatchmakingServers_v002() == directory);
    // A game that kept the original interface before sign-in can now use it.
    using Request = void*(*)(void*, AppId_t, void**, uint32_t, void*);
    auto nativeRequest = reinterpret_cast<Request>((*static_cast<void***>(early))[0]);
    assert(nativeRequest(early, 4000, nullptr, 0, &listener) == &listener);
    assert(SteamAPI_ISteamMatchmakingServers_RequestInternetServerList(early, 4000, nullptr, 0, &listener) == &listener);
    g_gh_engine_state = -1;
    assert(!nativeRequest(early, 4000, nullptr, 0, &listener));
}
