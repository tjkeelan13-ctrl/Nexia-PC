// The native and flat x64 server browser share the signed-in client's directory.
// A game can keep the fallback object across Steam startup. Each later request
// checks whether the runtime can now serve it. Steam owns request handles and
// delivers results to the game's original callback object.
static constexpr char kServerDirectoryVersion[] = "SteamMatchMakingServers002";
static bool gh_is_server_directory(const char* version) {
    return version && strcmp(version, kServerDirectoryVersion) == 0;
}

static void* gh_live_server_directory() {
    if (g_gh_engine_state != 2 || !g_gh_real_steamid) return nullptr;
    return gh_sc_get_iface(GH_SC_GetISteamMatchmakingServers, kServerDirectoryVersion, true);
}

static void* gh_directory_proxy();
static void* gh_directory_target(void* self) {
    return self == gh_directory_proxy() ? gh_live_server_directory() : self;
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestInternetServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    return gh_vcall<void*>(gh_directory_target(self), 0, nullptr, app, filters, count, listener);
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestLANServerList(void* self, AppId_t app, void* listener) {
    return gh_vcall<void*>(gh_directory_target(self), 1, nullptr, app, listener);
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestFriendsServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    return gh_vcall<void*>(gh_directory_target(self), 2, nullptr, app, filters, count, listener);
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestFavoritesServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    return gh_vcall<void*>(gh_directory_target(self), 3, nullptr, app, filters, count, listener);
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestHistoryServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    return gh_vcall<void*>(gh_directory_target(self), 4, nullptr, app, filters, count, listener);
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_RequestSpectatorServerList(void* self, AppId_t app, void** filters, uint32_t count, void* listener) {
    return gh_vcall<void*>(gh_directory_target(self), 5, nullptr, app, filters, count, listener);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_ReleaseRequest(void* self, void* request) {
    gh_vcallv(gh_directory_target(self), 6, request);
}

__declspec(dllexport) void* SteamAPI_ISteamMatchmakingServers_GetServerDetails(void* self, void* request, int index) {
    return gh_vcall<void*>(gh_directory_target(self), 7, nullptr, request, index);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_CancelQuery(void* self, void* request) {
    gh_vcallv(gh_directory_target(self), 8, request);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_RefreshQuery(void* self, void* request) {
    gh_vcallv(gh_directory_target(self), 9, request);
}

__declspec(dllexport) bool SteamAPI_ISteamMatchmakingServers_IsRefreshing(void* self, void* request) {
    return gh_vcall<bool>(gh_directory_target(self), 10, false, request);
}

__declspec(dllexport) int SteamAPI_ISteamMatchmakingServers_GetServerCount(void* self, void* request) {
    return gh_vcall<int>(gh_directory_target(self), 11, 0, request);
}

__declspec(dllexport) void SteamAPI_ISteamMatchmakingServers_RefreshServer(void* self, void* request, int index) {
    gh_vcallv(gh_directory_target(self), 12, request, index);
}

__declspec(dllexport) int SteamAPI_ISteamMatchmakingServers_PingServer(void* self, uint32_t ip, uint16_t port, void* listener) {
    return gh_vcall<int>(gh_directory_target(self), 13, -1, ip, port, listener);
}

__declspec(dllexport) int SteamAPI_ISteamMatchmakingServers_PlayerDetails(void* self, uint32_t ip, uint16_t port, void* listener) {
    return gh_vcall<int>(gh_directory_target(self), 14, -1, ip, port, listener);
}

__declspec(dllexport) int SteamAPI_ISteamMatchmakingServers_ServerRules(void* self, uint32_t ip, uint16_t port, void* listener) {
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
    void* directory = gh_live_server_directory();
    return directory ? directory : gh_directory_proxy();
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
