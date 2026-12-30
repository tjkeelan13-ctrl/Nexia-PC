// Resolve the real bridge's late-bound directory against a local test session.
#include <cassert>
#include <cstdint>
#include <atomic>
#include <cstring>

#define __declspec(x)
using AppId_t = uint32_t;
static int g_gh_engine_state = 0;
static uint64_t g_gh_real_steamid = 0;
using HSteamUser = int;
using HSteamPipe = int;
enum { GH_SC_GetISteamMatchmaking = 10, GH_SC_GetISteamMatchmakingServers = 11,
       GH_SC_GetISteamGenericInterface = 12, GH_SC_GetISteamNetworking = 16 };
static bool onlyGeneric;
static bool g_gh_manual_dispatch, cbEnabled = true;
static bool gh_native_cb_enabled() { return cbEnabled; }
static void gh_native_pump();
static void* g_gh_matchmaking;
static unsigned lookups;
static int matchmaking, networking, sockets;
static void* directory;
static void* gh_sc_get_iface(int slot, const char* version, bool useUser) {
    assert(useUser && version);
    if (std::strcmp(version, "SteamMatchMaking009")==0) { assert(slot==10); return &matchmaking; }
    if (std::strcmp(version, "SteamNetworking006")==0) { assert(slot==16); return &networking; }
    if (std::strcmp(version, "SteamNetworkingSockets012")==0) { assert(slot==12); return &sockets; }
    assert(std::strcmp(version, "SteamMatchMakingServers002")==0);
    ++lookups;
    if (slot==11 && onlyGeneric) return nullptr;
    assert(slot==(onlyGeneric ? 12 : 11));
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

namespace {
// Model a delayed refresh spanning several frames, with an unreachable row
// and successes after the failure.
constexpr int total = 2049;
static int filter, handle, row, successes, failures, completed;
static void* pairs[]{&filter};
static void* recipient;
static void* browser;
}
static void gh_native_pump() {
    assert(recipient && row < total);
    for (int i = 0; i < 160 && row < total; ++i) {
        if (row == 512)
            SteamAPI_ISteamMatchmakingServerListResponse_ServerFailedToRespond(recipient, &handle, row);
        else
            SteamAPI_ISteamMatchmakingServerListResponse_ServerResponded(recipient, &handle, row);
        if (row == 98) assert(!(GhSteamDirectoryProgress() & 1024));
        if (row == 99) assert(GhSteamDirectoryProgress() & 1024);
        ++row;
    }
    if (row == total)
        SteamAPI_ISteamMatchmakingServerListResponse_RefreshComplete(recipient, &handle, 0);
}
static void verifyBatches(void* early, void** methods) {
    browser = early;
    void* callbacks[] = {
        reinterpret_cast<void*>(+[](void* self, void* h, int index) {
            assert(self == recipient && h == &handle && index == row);
            assert(SteamAPI_ISteamMatchmakingServers_GetServerDetails(browser, h, index) == &row);
            ++successes;
        }),
        reinterpret_cast<void*>(+[](void* self, void* h, int index) {
            assert(self == recipient && h == &handle && index == 512);
            ++failures;
        }),
        reinterpret_cast<void*>(+[](void* self, void* h, int result) {
            assert(self == recipient && h == &handle && result == 0 && row == total);
            ++completed;
        })
    };
    void** table = callbacks;
    methods[0] = reinterpret_cast<void*>(+[](void* self, AppId_t app, void** filters, uint32_t count, void* cb) -> void* {
        assert(self == directory && app == 4000 && filters == pairs && count == 1);
        recipient = cb;
        return &handle;
    });
    methods[7] = reinterpret_cast<void*>(+[](void* self, void* h, int index) -> void* {
        assert(self == directory && h == &handle && index == row);
        return &row;
    });
    methods[11] = reinterpret_cast<void*>(+[](void* self, void* h) {
        assert(self == directory && h == &handle);
        return row;
    });
    const auto before = lookups;
    assert(SteamAPI_ISteamMatchmakingServers_RequestInternetServerList(browser,4000,pairs,1,&table)==&handle);
    assert(recipient == &table && !SteamAPI_ISteamMatchmakingServers_GetServerCount(browser,&handle));
    g_gh_manual_dispatch = true;
    gh_client_directory_frame(nullptr);
    g_gh_manual_dispatch = false;
    cbEnabled = false;
    gh_client_directory_frame(nullptr);
    cbEnabled = true;
    assert(!row);
    for (int i = 0; i < 20 && !completed; ++i) gh_client_directory_frame(nullptr);
    assert(successes == total - 1 && failures == 1 && completed == 1);
    assert(SteamAPI_ISteamMatchmakingServers_GetServerCount(browser,&handle) == total && lookups == before);
    GhSteamDirectoryObserve(1);
    row = 99;
    assert(SteamAPI_ISteamMatchmakingServers_GetServerCount(browser,&handle) == 99);
    assert(GhSteamDirectoryProgress() == (8|128));
    row = 100;
    assert(SteamAPI_ISteamMatchmakingServers_GetServerCount(browser,&handle) == 100);
    assert(GhSteamDirectoryProgress() == (8|128|1024));
    recipient = nullptr;
}
static void verifyFavoriteReads() {
    void* slots[] = {
        reinterpret_cast<void*>(+[](void* self) { assert(self == g_gh_matchmaking); return 1; }),
        reinterpret_cast<void*>(+[](void* self, int i, AppId_t* app, uint32_t* ip, uint16_t* port,
                uint16_t* query, uint32_t* flags, uint32_t* time) {
            assert(self == g_gh_matchmaking && i == 0);
            *app = 4000; *ip = 0; *port = 1; *query = 2; *flags = 3; *time = 4;
            return true;
        })
    };
    void** table = slots;
    g_gh_matchmaking = &table;
    AppId_t app{};
    uint32_t ip = 1, flags{}, time{};
    uint16_t port{}, query{};
    assert(SteamAPI_ISteamMatchmaking_GetFavoriteGameCount(nullptr)==1);
    assert(SteamAPI_ISteamMatchmaking_GetFavoriteGame(nullptr,0,&app,&ip,&port,&query,&flags,&time));
    assert(app == 4000 && ip == 0 && port == 1 && query == 2 && flags == 3 && time == 4);
    g_gh_matchmaking = nullptr;
}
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
    assert(GhSteamDirectoryProgress()==0); // sharing disabled
    assert(gh_client_networking(nullptr,1,1,"SteamNetworking006")==&networking);
    assert(gh_client_matchmaking(nullptr,1,1,"SteamMatchMaking009")==&matchmaking);
    assert(gh_client_multiplayer(nullptr,1,1,"SteamNetworking006")==&networking);
    assert(gh_client_multiplayer(nullptr,1,1,"SteamMatchMaking009")==&matchmaking);
    assert(gh_client_multiplayer(nullptr,1,1,"SteamNetworkingSockets012")==&sockets);
    assert(!gh_client_networking(nullptr,1,1,"SteamMatchMaking009"));
    assert(!gh_client_matchmaking(nullptr,1,1,"SteamMatchMakingServers002"));
    assert(!gh_client_multiplayer(nullptr,1,1,"SteamClient021"));
    assert(!gh_client_multiplayer(nullptr,1,1,"SteamNetworking099"));
    assert(!gh_client_multiplayer(nullptr,1,1,nullptr));

    GhSteamDirectoryObserve(1);
    assert(!GhSteamDirectoryProgress());
    onlyGeneric=true;
    lookups=0;
    assert(gh_client_multiplayer(nullptr,1,1,"SteamMatchMakingServers002")==early);
    assert(gh_client_directory(nullptr,1,1,"SteamMatchMakingServers002")==early);
    assert(!GhSteamDirectoryProgress()); // accessor alone is not an action
    void* saved=directory;
    directory=nullptr;
    assert(!nativeRequest(early,4000,nullptr,0,&listener));
    assert(GhSteamDirectoryProgress()==(1|16|64) && lookups==2);
    directory=saved;
    assert(nativeRequest(early,4000,nullptr,0,&listener)==&listener);
    assert(GhSteamDirectoryProgress()==(1|8|16|32|64) && lookups==4);
    methods[7]=reinterpret_cast<void*>(+[](void* self,void* h,int i) -> void* {
        assert(self==directory && h && i==0);
        return h;
    });
    methods[11]=reinterpret_cast<void*>(+[](void* self,void* h) -> int {
        assert(self==directory && h);
        return 3;
    });
    for (int i=0; i<100; ++i) {
        assert(SteamAPI_ISteamMatchmakingServers_GetServerCount(early,&listener)==3);
        assert(SteamAPI_ISteamMatchmakingServers_GetServerDetails(early,&listener,0)==&listener);
    }
    assert(lookups==4 && GhSteamDirectoryProgress()==(1|8|16|32|64|128|256));
    verifyBatches(early,methods);
    verifyFavoriteReads();
    g_gh_engine_state = -1;
    assert(SteamAPI_ISteamMatchmaking_GetFavoriteGameCount(nullptr)==0);
    gh_client_directory_frame(nullptr);
    assert(!nativeRequest(early, 4000, nullptr, 0, &listener));
    assert(!gh_client_multiplayer(nullptr,1,1,"SteamNetworking006"));
    GhSteamDirectoryObserve(1);
    assert(!GhSteamDirectoryProgress());
    g_gh_engine_state=2;
    directory=nullptr;
    assert(!SteamAPI_ISteamMatchmakingServers_RequestLANServerList(early,4000,&listener));
    assert(GhSteamDirectoryProgress()==(2|16|64) && lookups==8);
    GhSteamDirectoryObserve(0);
    assert(!nativeRequest(early,4000,nullptr,0,&listener));
    assert(!GhSteamDirectoryProgress());
}
