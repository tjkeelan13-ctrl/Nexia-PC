// The native and flat x64 server browser share the signed-in client's directory.
// A game can keep the fallback object across Steam startup. Each later request
// checks whether the runtime can now serve it. Steam owns request handles and
// delivers results to the game's original callback object.
static constexpr char kServerDirectoryVersion[] = "SteamMatchMakingServers002";
static bool gh_is_server_directory(const char* version) {
    return version && strcmp(version, kServerDirectoryVersion) == 0;
}

// Only per-launch flags cross the sampler boundary. The observer never visits
// Steam, a server, a request, or the game's listener from a background thread.
enum GhDirectoryStep : unsigned {
    kGhInternet = 1, kGhLan = 2, kGhOtherList = 4, kGhDirectoryReady = 8,
    kGhNoDirectory = 16, kGhListStarted = 32, kGhListRejected = 64,
    kGhRows = 128, kGhDetail = 256, kGhSingleServer = 512,
    kGhHundredRows = 1024, kGhConnecting = 2048, kGhConnectionHandle = 4096,
    kGhListPump = 2048, kGhListComplete = 4096, // Internet-list mode only
    kGhObserving = 1u << 31
};
static std::atomic<unsigned> g_gh_directory_bits{};
static std::atomic<void*> g_gh_session_directory{};
__declspec(dllexport) void GhSteamDirectoryObserve(int enabled) {
    // Called before any guest thread starts. Never retain a directory between launches.
    gh_close_internet_lists();
    g_gh_directory_bits.store(enabled ? unsigned(kGhObserving) : 0u);
}
__declspec(dllexport) unsigned GhSteamDirectoryProgress() {
    return g_gh_directory_bits.load(std::memory_order_relaxed) & 0x1fffu;
}
static void gh_directory_note(unsigned flags) {
    auto old = g_gh_directory_bits.load(std::memory_order_relaxed);
    while ((old & kGhObserving) && (old & flags) != flags) {
        unsigned next = old | flags;
        if (flags == kGhInternet) next &= ~(kGhConnecting|kGhConnectionHandle);
        if (g_gh_directory_bits.compare_exchange_weak(old, next, std::memory_order_relaxed)) break;
    }
}
static void gh_directory_connection(unsigned flags) {
    auto old = g_gh_directory_bits.load(std::memory_order_relaxed);
    while ((old & kGhObserving) && !(old & kGhInternet) && (old & flags) != flags &&
           !g_gh_directory_bits.compare_exchange_weak(old, old | flags, std::memory_order_relaxed)) {}
}

// Legacy native clients can call a specific accessor or request the same
// version through the generic one. Restrict the facade to known public names.
// Never expose SteamClient itself, create a pipe/user, or change sign-in.
static void* gh_multiplayer_interface(int slot, const char* version) {
    if (g_gh_engine_state != 2 || !g_gh_real_steamid) return nullptr;
    void* iface = gh_sc_get_iface(slot, version, true);
    if (!iface && slot != GH_SC_GetISteamGenericInterface)
        iface = gh_sc_get_iface(GH_SC_GetISteamGenericInterface, version, true);
    return iface;
}
static void* gh_live_server_directory() {
    if (g_gh_engine_state != 2 || !g_gh_real_steamid) return nullptr;
    // Keep all operations for a GMod request on one directory, also when
    // sharing is off. The cache is cleared at shutdown and session boundaries.
    if (void* cached = g_gh_session_directory.load()) return cached;
    void* p = gh_multiplayer_interface(GH_SC_GetISteamMatchmakingServers, kServerDirectoryVersion);
    if (p && (gh_target_appid() == 4000 || (g_gh_directory_bits.load(std::memory_order_relaxed) & kGhObserving)))
        g_gh_session_directory.store(p);
    return p;
}

static void* gh_directory_proxy();
static void* gh_directory_target(void* self) {
    if (self != gh_directory_proxy()) return self;
    void* target = gh_live_server_directory();
    gh_directory_note(target ? kGhDirectoryReady : kGhNoDirectory);
    return target;
}

static void* gh_list_result(void* request) {
    gh_directory_note(request ? kGhListStarted : kGhListRejected);
    return request;
}

#include "gh_steam_server_poll.h"

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestInternetServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    gh_directory_note(kGhInternet);
    void* target = gh_directory_target(self);
    if (self == gh_directory_proxy() && target && listener && app == 4000 && gh_target_appid() == app)
        return gh_list_result(gh_start_internet(target,app,filters,count,listener));
    return gh_list_result(gh_vcall<void*>(target, 0, nullptr, app, filters, count, listener));
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestLANServerList(void* self, AppId_t app, void* listener) {
    gh_directory_note(kGhLan);
    return gh_list_result(gh_vcall<void*>(gh_directory_target(self), 1, nullptr, app, listener));
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestFriendsServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    gh_directory_note(kGhOtherList);
    return gh_list_result(gh_vcall<void*>(gh_directory_target(self), 2, nullptr, app, filters, count, listener));
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestFavoritesServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    gh_directory_note(kGhOtherList);
    return gh_list_result(gh_vcall<void*>(gh_directory_target(self), 3, nullptr, app, filters, count, listener));
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestHistoryServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    gh_directory_note(kGhOtherList);
    return gh_list_result(gh_vcall<void*>(gh_directory_target(self), 4, nullptr, app, filters, count, listener));
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestSpectatorServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    gh_directory_note(kGhOtherList);
    return gh_list_result(gh_vcall<void*>(gh_directory_target(self), 5, nullptr, app, filters, count, listener));
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_ReleaseRequest(void* self, void* request) {
    auto* target = gh_directory_target(self);
    gh_manage_list(target, request, GhListAction::Release);
    gh_vcallv(target, 6, request);
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_GetServerDetails(void* self, void* request, int index) {
    void* detail = gh_vcall<void*>(gh_directory_target(self), 7, nullptr, request, index);
    // Callback-driven callers may fetch rows without asking for a total. A
    // valid zero-based 99th index proves the directory reached 100 positions.
    if (detail) gh_directory_note(index >= 99 ? (kGhDetail | kGhHundredRows) : kGhDetail);
    return detail;
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_CancelQuery(void* self, void* request) {
    auto* target = gh_directory_target(self);
    gh_manage_list(target, request, GhListAction::Cancel);
    gh_vcallv(target, 8, request);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_RefreshQuery(void* self, void* request) {
    auto* target = gh_directory_target(self);
    gh_manage_list(target, request, GhListAction::Restart);
    gh_vcallv(target, 9, request);
}

__declspec(dllexport) bool SteamAPI_ISteamMatchmakingServers_IsRefreshing(void* self, void* request) {
    return gh_vcall<bool>(gh_directory_target(self), 10, false, request);
}

__declspec(dllexport) int SteamAPI_ISteamMatchmakingServers_GetServerCount(void* self, void* request) {
    const int count = gh_vcall<int>(gh_directory_target(self), 11, 0, request);
    if (count > 0) gh_directory_note(count >= 100 ? (kGhRows | kGhHundredRows) : kGhRows);
    return count;
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_RefreshServer(void* self, void* request, int index) {
    auto* target = gh_directory_target(self);
    gh_manage_list(target, request, GhListAction::RefreshOne, index);
    gh_vcallv(target, 12, request, index);
}

__declspec(dllexport) int SteamAPI_ISteamMatchmakingServers_PingServer(void* self, uint32_t ip, uint16_t port, void* listener) {
    gh_directory_note(kGhSingleServer);
    return gh_vcall<int>(gh_directory_target(self), 13, -1, ip, port, listener);
}

__declspec(dllexport) int SteamAPI_ISteamMatchmakingServers_PlayerDetails(void* self, uint32_t ip, uint16_t port, void* listener) {
    gh_directory_note(kGhSingleServer);
    return gh_vcall<int>(gh_directory_target(self), 14, -1, ip, port, listener);
}

__declspec(dllexport) int SteamAPI_ISteamMatchmakingServers_ServerRules(void* self, uint32_t ip, uint16_t port, void* listener) {
    gh_directory_note(kGhSingleServer);
    return gh_vcall<int>(gh_directory_target(self), 15, -1, ip, port, listener);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_CancelServerQuery(void* self, int query) {
    gh_vcallv(gh_directory_target(self), 16, query);
}

static void* gh_directory_proxy() {
    // Public 002 interface order. Flat exports accept the same x64 self pointer.
    static void* const methods[] = {
        (void*)&SteamAPI_ISteamMatchmakingServers_RequestInternetServerList,
        (void*)&SteamAPI_ISteamMatchmakingServers_RequestLANServerList,
        (void*)&SteamAPI_ISteamMatchmakingServers_RequestFriendsServerList,
        (void*)&SteamAPI_ISteamMatchmakingServers_RequestFavoritesServerList,
        (void*)&SteamAPI_ISteamMatchmakingServers_RequestHistoryServerList,
        (void*)&SteamAPI_ISteamMatchmakingServers_RequestSpectatorServerList,
        (void*)&SteamAPI_ISteamMatchmakingServers_ReleaseRequest,
        (void*)&SteamAPI_ISteamMatchmakingServers_GetServerDetails,
        (void*)&SteamAPI_ISteamMatchmakingServers_CancelQuery,
        (void*)&SteamAPI_ISteamMatchmakingServers_RefreshQuery,
        (void*)&SteamAPI_ISteamMatchmakingServers_IsRefreshing,
        (void*)&SteamAPI_ISteamMatchmakingServers_GetServerCount,
        (void*)&SteamAPI_ISteamMatchmakingServers_RefreshServer,
        (void*)&SteamAPI_ISteamMatchmakingServers_PingServer,
        (void*)&SteamAPI_ISteamMatchmakingServers_PlayerDetails,
        (void*)&SteamAPI_ISteamMatchmakingServers_ServerRules,
        (void*)&SteamAPI_ISteamMatchmakingServers_CancelServerQuery,
    };
    static void* const* table = methods;
    return &table;
}

__declspec(dllexport) void* SteamAPI_SteamMatchmakingServers_v002() {
    // The compatibility fix must work independently of the sharing choice.
    if (gh_target_appid() == 4000 || (g_gh_directory_bits.load(std::memory_order_relaxed) & kGhObserving))
        return gh_directory_proxy();
    void* directory = gh_live_server_directory();
    return directory ? directory : gh_directory_proxy();
}

static void* gh_client_directory(void*, HSteamUser, HSteamPipe, const char* version) {
    return gh_is_server_directory(version) ? SteamAPI_SteamMatchmakingServers_v002() : nullptr;
}
static void* gh_client_matchmaking(void*, HSteamUser, HSteamPipe, const char* version) {
    return version && !strcmp(version, "SteamMatchMaking009")
        ? gh_multiplayer_interface(GH_SC_GetISteamMatchmaking, version) : nullptr;
}
// Older native callers can explicitly advance the client through its frame
// method. Use the same guarded pump as RunCallbacks. Never drain a queue that
// the game chose to dispatch manually, or run callbacks on a sampler thread.
static void gh_client_directory_frame(void*) {
    if (g_gh_engine_state == 2 && g_gh_real_steamid && !g_gh_manual_dispatch && gh_native_cb_enabled())
        gh_native_pump();
}

// The menu looks up favorite status while rendering rows. A nonzero count
// followed by a permanently stubbed lookup leaves every record unreadable.
// Resolve both reads on the same signed-in interface. Steam owns the records.
static void* gh_favorites() {
    if (g_gh_engine_state != 2 || !g_gh_real_steamid) return nullptr;
    return g_gh_matchmaking ? g_gh_matchmaking : gh_client_matchmaking(nullptr, 0, 0, "SteamMatchMaking009");
}
__declspec(dllexport) int SteamAPI_ISteamMatchmaking_GetFavoriteGameCount(void*) {
    return gh_vcall<int>(gh_favorites(), 0, 0);
}
__declspec(dllexport) bool SteamAPI_ISteamMatchmaking_GetFavoriteGame(void*, int index, AppId_t* app,
        uint32_t* ip, uint16_t* port, uint16_t* queryPort, uint32_t* flags, uint32_t* lastPlayed) {
    return gh_vcall<bool>(gh_favorites(), 1, false, index, app, ip, port, queryPort, flags, lastPlayed);
}

static void* gh_client_networking(void*, HSteamUser, HSteamPipe, const char* version) {
    return version && !strcmp(version, "SteamNetworking006")
        ? gh_multiplayer_interface(GH_SC_GetISteamNetworking, version) : nullptr;
}
static void* gh_client_multiplayer(void* self, HSteamUser user, HSteamPipe pipe, const char* version) {
    if (!version) return nullptr;
    if (gh_is_server_directory(version)) return gh_client_directory(self, user, pipe, version);
    if (!strcmp(version, "SteamMatchMaking009")) return gh_client_matchmaking(self, user, pipe, version);
    if (!strcmp(version, "SteamNetworking006")) return gh_client_networking(self, user, pipe, version);
    if (!strcmp(version, "SteamNetworkingSockets012") || !strcmp(version, "SteamNetworkingMessages002") ||
        !strcmp(version, "SteamNetworkingUtils004"))
        return gh_multiplayer_interface(GH_SC_GetISteamGenericInterface, version);
    return nullptr;
}

// Some native wrappers deliver directory notifications through flat exports.
__declspec(dllexport) void SteamAPI_ISteamMatchmakingServerListResponse_ServerResponded(void* self, void* request, int index) {
    gh_vcallv(self, 0, request, index);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServerListResponse_ServerFailedToRespond(void* self, void* request, int index) {
    gh_vcallv(self, 1, request, index);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServerListResponse_RefreshComplete(void* self, void* request, int result) {
    gh_vcallv(self, 2, request, result);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingPingResponse_ServerResponded(void* self, const void* server) {
    gh_vcallv(self, 0, server);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingPingResponse_ServerFailedToRespond(void* self) {
    gh_vcallv(self, 1);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingPlayersResponse_AddPlayerToList(void* self, const char* name, int score, float played) {
    gh_vcallv(self, 0, name, score, played);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingPlayersResponse_PlayersFailedToRespond(void* self) {
    gh_vcallv(self, 1);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingPlayersResponse_PlayersRefreshComplete(void* self) {
    gh_vcallv(self, 2);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingRulesResponse_RulesResponded(void* self, const char* rule, const char* value) {
    gh_vcallv(self, 0, rule, value);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingRulesResponse_RulesFailedToRespond(void* self) {
    gh_vcallv(self, 1);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingRulesResponse_RulesRefreshComplete(void* self) {
    gh_vcallv(self, 2);
}
