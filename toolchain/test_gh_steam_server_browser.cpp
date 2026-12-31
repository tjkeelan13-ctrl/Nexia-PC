// Link only the Windows loader. Exercise the staged x64 bridge by its shipped
// exports, without starting Steam or contacting a directory server.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

static void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "Server browser fixture failed: %s\n", what);
        std::exit(1);
    }
}

using List = void* (*)(void*, uint32_t, void**, uint32_t, void*);
using Lan = void* (*)(void*, uint32_t, void*);
using Operation = void (*)(void*, void*);
using Details = void* (*)(void*, void*, int);
using Refreshing = bool (*)(void*, void*);
using Count = int (*)(void*, void*);
using RefreshOne = void (*)(void*, void*, int);
using Query = int (*)(void*, uint32_t, uint16_t, void*);
using CancelOne = void (*)(void*, int);

// Public 002 x64 entry order. The test builds this table independently of the
// implementation to catch a slot shift even when every export still exists.
struct Methods {
    List internet;
    Lan lan;
    List friends, favorites, history, spectator;
    Operation release;
    Details details;
    Operation cancel, refresh;
    Refreshing refreshing;
    Count count;
    RefreshOne refreshOne;
    Query ping, players, rules;
    CancelOne cancelOne;
};
static_assert(sizeof(void*) == 8 && sizeof(Methods) == 17 * sizeof(void*));

template<class Fn> static Fn symbol(HMODULE dll, const char* name)
{
    const auto address = GetProcAddress(dll, name);
    check(address != nullptr, name);
    return reinterpret_cast<Fn>(address);
}
static Methods exports(HMODULE dll)
{
#define BIND(type, name) symbol<type>(dll, "SteamAPI_ISteamMatchmakingServers_" #name)
    return {BIND(List,RequestInternetServerList), BIND(Lan,RequestLANServerList),
            BIND(List,RequestFriendsServerList), BIND(List,RequestFavoritesServerList),
            BIND(List,RequestHistoryServerList), BIND(List,RequestSpectatorServerList),
            BIND(Operation,ReleaseRequest), BIND(Details,GetServerDetails), BIND(Operation,CancelQuery),
            BIND(Operation,RefreshQuery), BIND(Refreshing,IsRefreshing), BIND(Count,GetServerCount),
            BIND(RefreshOne,RefreshServer), BIND(Query,PingServer), BIND(Query,PlayerDetails),
            BIND(Query,ServerRules), BIND(CancelOne,CancelServerQuery)};
#undef BIND
}

struct Listener {
    virtual void responded(void* request, int index) { last = request; row = index; ++responses; }
    virtual void failed(void* request, int index) { last = request; row = index; ++failures; }
    virtual void complete(void* request, int result) { last = request; completion = result; ++completions; }
    void* last{};
    int row = -1, completion = -1, responses{}, failures{}, completions{};
};
struct Request {
    int detail{};
    Listener* recipient{};
    bool live{}, refreshing{};
};
constexpr uint32_t app = 0xabcdef01;
constexpr uint32_t ip = 0xc0000201; // documentation address; never passed to a socket
constexpr uint16_t port = 43210;
static int key, value;
static void* filters[]{&key, &value};
static std::array<Listener,6> listeners;
static std::array<Request,6> requests;
static int queryRecipient, cancelled = -1;
static struct { const Methods* vtable; } mock;

template<size_t Route> static void* start(void* self, uint32_t id, void** pairs, uint32_t n, void* recipient)
{
    check(self == &mock && id == app, "list self/app");
    check(pairs == (Route == 1 ? nullptr : filters) && n == (Route == 1 ? 0 : 2), "opaque filter pointer/count");
    check(recipient == &listeners[Route], "list recipient or slot");
    auto& r = requests[Route];
    check(!r.live, "request already live");
    r = {int(Route)+17, static_cast<Listener*>(recipient), true, true};
    return &r;
}
static void* startLan(void* self, uint32_t id, void* recipient)
{
    return start<1>(self,id,nullptr,0,recipient);
}
static Request& active(void* self, void* id)
{
    check(self == &mock, "request receiver");
    for (auto& r : requests) {
        if (&r == id && r.live) return r;
    }
    check(false, "invalid/released request");
    std::abort();
}
template<int Kind> static int query(void* self, uint32_t addr, uint16_t p, void* recipient)
{
    check(self == &mock && addr == ip && p == port && recipient == &queryRecipient, "individual query arguments");
    return 0x10000+Kind;
}
static const Methods methods{
    start<0>, startLan, start<2>, start<3>, start<4>, start<5>,
    [](void* s, void* h) { active(s,h).live = false; },
    [](void* s, void* h, int i) -> void* { auto& r=active(s,h); return i == 1 ? &r.detail : nullptr; },
    [](void* s, void* h) { active(s,h).refreshing = false; },
    [](void* s, void* h) { active(s,h).refreshing = true; },
    [](void* s, void* h) { return active(s,h).refreshing; },
    [](void* s, void* h) { return active(s,h).detail; },
    [](void* s, void* h, int i) {
        auto& r = active(s,h);
        if (i == 1) r.recipient->responded(h,i); else r.recipient->failed(h,i);
        r.recipient->complete(h,0);
        r.refreshing = false;
    },
    query<13>, query<14>, query<15>,
    [](void* s, int h) { check(s == &mock,"cancel individual receiver"); cancelled = h; }
};

static void verifyForwarding(const Methods& api)
{
    mock.vtable = &methods;
    std::array<void*,6> handles{
        api.internet(&mock,app,filters,2,&listeners[0]), api.lan(&mock,app,&listeners[1]),
        api.friends(&mock,app,filters,2,&listeners[2]), api.favorites(&mock,app,filters,2,&listeners[3]),
        api.history(&mock,app,filters,2,&listeners[4]), api.spectator(&mock,app,filters,2,&listeners[5])
    };
    for (size_t i = 0; i < handles.size(); ++i) {
        auto h = handles[i];
        check(h == &requests[i] && api.refreshing(&mock,h), "distinct live list handle");
        check(api.count(&mock,h) == int(i)+17 && api.details(&mock,h,1) == &requests[i].detail, "list count and borrowed detail");
        check(!api.details(&mock,h,-1), "unknown detail");
        api.cancel(&mock,h);
        check(!api.refreshing(&mock,h) && requests[i].live, "cancel retains request");
        if (i + 1 < handles.size())
            check(api.refreshing(&mock, handles[i + 1]), "independent pending request");
        api.refresh(&mock,h);
        check(api.refreshing(&mock,h), "refresh existing request");
        api.refreshOne(&mock,h,1);
        api.refreshOne(&mock,h,9);
        const auto& cb = listeners[i];
        check(cb.last == h && cb.row == 9 && cb.responses == 1 && cb.failures == 1 &&
              cb.completions == 2 && cb.completion == 0, "recipient receives original callbacks and request");
        api.release(&mock,h);
        check(!requests[i].live,"release forwarded exactly once");
    }
    check(api.ping(&mock,ip,port,&queryRecipient)==0x1000d &&
          api.players(&mock,ip,port,&queryRecipient)==0x1000e &&
          api.rules(&mock,ip,port,&queryRecipient)==0x1000f, "individual query handles");
    api.cancelOne(&mock,0x1000e);
    check(cancelled==0x1000e,"individual query cancellation");
}

static void verifyOffline(const Methods& api, void* self)
{
    Listener listener;
    for (auto list : {api.internet,api.friends,api.favorites,api.history,api.spectator})
        check(list(self,app,filters,2,&listener)==nullptr,"offline filtered list");
    check(!api.lan(self,app,&listener) && !api.details(self,nullptr,0) && !api.refreshing(self,nullptr) &&
          api.count(self,nullptr)==0, "offline native defaults");
    for (auto operation : {api.release,api.cancel,api.refresh}) operation(self,nullptr);
    api.refreshOne(self,nullptr,2);
    for (auto request : {api.ping,api.players,api.rules})
        check(request(self,ip,port,&listener)==-1,"offline invalid query handle");
    api.cancelOne(self,-1);
    check(!listener.responses && !listener.failures && !listener.completions, "offline invented a callback");
}

// SteamNetworkingSockets012 starts with two address-based UDP methods. Pass
// opaque packed addresses/options unchanged across the packaged flat API.
struct NetAddress { std::array<uint8_t, 16> ipv6; uint16_t port; };
static_assert(sizeof(NetAddress) == 18);
using OpenSocket = uint32_t (*)(void*, const NetAddress*, int, const void*);
struct SocketFixture {
    const OpenSocket* table;
    NetAddress local{}, remote{};
    uint64_t options[4]{};
    int listeners{}, joins{};
};
static void verifyDirectSockets(HMODULE dll)
{
    const auto listen = symbol<OpenSocket>(dll, "SteamAPI_ISteamNetworkingSockets_CreateListenSocketIP");
    const auto join = symbol<OpenSocket>(dll, "SteamAPI_ISteamNetworkingSockets_ConnectByIPAddress");
    const auto local = symbol<void* (*)()>(dll, "SteamAPI_SteamNetworkingSockets_v012")();
    const OpenSocket methods[]{
        [](void* self, const NetAddress* addr, int count, const void* options) -> uint32_t {
            auto& fixture = *static_cast<SocketFixture*>(self);
            check(addr == &fixture.local && count == 0 && !options, "direct listen arguments");
            return ++fixture.listeners == 1 ? 0x10023 : 0; // runtime rejects a second bind
        },
        [](void* self, const NetAddress* addr, int count, const void* options) -> uint32_t {
            auto& fixture = *static_cast<SocketFixture*>(self);
            check(addr == &fixture.remote && count == 2 && options == fixture.options, "direct join arguments");
            ++fixture.joins;
            return 0x20054;
        }
    };
    SocketFixture fixture{methods};
    using Set4 = void (*)(NetAddress*, uint32_t, uint16_t);
    using Set6 = void (*)(NetAddress*, const uint8_t*, uint16_t);
    using Parse = bool (*)(NetAddress*, const char*);
    using Format = void (*)(const NetAddress*, char*, size_t, bool);
    const auto set4 = symbol<Set4>(dll, "SteamAPI_SteamNetworkingIPAddr_SetIPv4");
    const auto set6 = symbol<Set6>(dll, "SteamAPI_SteamNetworkingIPAddr_SetIPv6");
    const auto get4 = symbol<uint32_t(*)(NetAddress*)>(dll, "SteamAPI_SteamNetworkingIPAddr_GetIPv4");
    const auto v4 = symbol<bool(*)(NetAddress*)>(dll, "SteamAPI_SteamNetworkingIPAddr_IsIPv4");
    const auto loopback = symbol<bool(*)(NetAddress*)>(dll, "SteamAPI_SteamNetworkingIPAddr_IsLocalHost");
    const auto setLoopback = symbol<void(*)(NetAddress*,uint16_t)>(dll, "SteamAPI_SteamNetworkingIPAddr_SetIPv6LocalHost");
    const auto equal = symbol<bool(*)(NetAddress*,NetAddress*)>(dll, "SteamAPI_SteamNetworkingIPAddr_IsEqualTo");
    const auto parse = symbol<Parse>(dll, "SteamAPI_SteamNetworkingIPAddr_ParseString");
    const auto format = symbol<Format>(dll, "SteamAPI_SteamNetworkingIPAddr_ToString");
    const auto utilParse = symbol<bool(*)(void*,NetAddress*,const char*)>(dll, "SteamAPI_ISteamNetworkingUtils_SteamNetworkingIPAddr_ParseString");
    const auto utilFormat = symbol<void(*)(void*,const NetAddress*,char*,size_t,bool)>(dll, "SteamAPI_ISteamNetworkingUtils_SteamNetworkingIPAddr_ToString");
    NetAddress addr{};
    const std::array<uint8_t,16> v6loop{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1};
    set6(&addr, v6loop.data(), 27015);
    check(addr.ipv6 == v6loop && addr.port == 27015 && loopback(&addr) && !v4(&addr), "packed IPv6 endpoint");
    setLoopback(&fixture.local, 27015);
    check(equal(&fixture.local,&addr), "IPv6 loopback constructor");
    set4(&fixture.remote, 0x7f000001u, 27015);
    check(v4(&fixture.remote) && loopback(&fixture.remote) && get4(&fixture.remote) == 0x7f000001u, "IPv4-mapped endpoint");
    check(fixture.remote.ipv6[10] == 0xff && fixture.remote.ipv6[11] == 0xff &&
          fixture.remote.ipv6[12] == 127 && fixture.remote.ipv6[15] == 1 && fixture.remote.port == 27015, "IPv4 network byte order");
    char text[64]{};
    format(&fixture.remote,text,sizeof(text),true);
    check(strcmp(text,"127.0.0.1:27015") == 0 && parse(&addr,text) && equal(&addr,&fixture.remote), "IPv4 endpoint round trip");
    utilFormat(nullptr,&fixture.local,text,sizeof(text),true);
    check(strcmp(text,"[::1]:27015") == 0 && utilParse(nullptr,&addr,text) && equal(&addr,&fixture.local), "IPv6 endpoint round trip");
    check(parse(&addr,"::1") && !addr.port && loopback(&addr), "unbracketed IPv6 without port");
    check(parse(&addr,"[2001:db8::1]:65535") && addr.port == 65535, "largest port");
    format(&addr,text,sizeof(text),false);
    check(strcmp(text,"2001:db8::1") == 0, "bare numeric formatting");
    char small[4] = {'?', '?', '?', '!'};
    format(&addr,small,3,true);
    check(small[2] == 0 && small[3] == '!', "bounded numeric formatting");
    const auto saved = addr;
    for (const char* bad : {"", "not-a-host", "127.0.0.1:", "[::1]:-1", "[::1]:65536", "[::1]extra", "256.1.1.1"})
        check(!parse(&addr,bad) && memcmp(&saved,&addr,sizeof(addr)) == 0, "malformed endpoint rejected");
    symbol<void(*)(NetAddress*)>(dll, "SteamAPI_SteamNetworkingIPAddr_Clear")(&addr);
    check(!addr.port && symbol<bool(*)(NetAddress*)>(dll, "SteamAPI_SteamNetworkingIPAddr_IsIPv6AllZeros")(&addr), "clear endpoint");
    for (void* unavailable : {local, static_cast<void*>(nullptr)}) {
        check(!listen(unavailable, &fixture.local, 0, nullptr), "offline listener");
        check(!join(unavailable, &fixture.remote, 2, fixture.options), "offline join");
    }
    check(listen(&fixture, &fixture.local, 0, nullptr) == 0x10023, "runtime listen handle");
    check(!listen(&fixture, &fixture.local, 0, nullptr), "runtime bind failure");
    check(join(&fixture, &fixture.remote, 2, fixture.options) == 0x20054 && fixture.joins == 1, "runtime connection handle");
}

int wmain(int argc, wchar_t** argv)
{
    check(argc == 2, "expected path to staged x64 bridge");
    const auto path = std::filesystem::absolute(argv[1]);
    HMODULE dll = LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    check(dll!=nullptr,"load packaged DLL");
    constexpr const char* version = "SteamMatchMakingServers002";
    using Access = void* (*)(void*,int,int,const char*);
    const auto create = symbol<void* (*)(const char*)>(dll,"SteamInternal_CreateInterface");
    const auto user = symbol<void* (*)(int,const char*)>(dll,"SteamInternal_FindOrCreateUserInterface");
    const auto directory = symbol<Access>(dll,"SteamAPI_ISteamClient_GetISteamMatchmakingServers");
    const auto generic = symbol<Access>(dll,"SteamAPI_ISteamClient_GetISteamGenericInterface");
    const auto flat = exports(dll);
    const auto observe = symbol<void(*)(int)>(dll,"GhSteamDirectoryObserve");
    const auto progress = symbol<unsigned(*)()>(dll,"GhSteamDirectoryProgress");
    void* proxy = symbol<void* (*)()>(dll,"SteamAPI_SteamMatchmakingServers_v002")();
    check(proxy && user(1,version)==proxy && create(version)==proxy, "canonical offline directory");
    for (const char* name : {"SteamClient013","SteamClient014","SteamClient015","SteamClient016",
                              "SteamClient017","SteamClient020","SteamClient021"}) {
        void* client = create(name);
        check(client!=nullptr,"legacy client facade");
        auto table = *static_cast<void***>(client);
        if (std::strcmp(name, "SteamClient017") <= 0)
            reinterpret_cast<void(*)(void*)>(table[19])(client); // no pump before sign-in
        const auto slot = reinterpret_cast<Access>(table[11]);
        check(reinterpret_cast<Access>(table[12])(client,1,1,version)==proxy, "generic native directory");
        check(!reinterpret_cast<Access>(table[10])(client,1,1,"SteamMatchMaking009") &&
              !reinterpret_cast<Access>(table[16])(client,1,1,"SteamNetworking006"), "offline client methods");
        check(slot && slot(client,1,1,version)==proxy && directory(client,1,1,version)==proxy &&
              generic(client,1,1,version)==proxy, "slot 11 and flat client accessors agree");
        for (const char* invalid : {static_cast<const char*>(nullptr),"","SteamMatchMakingServers099"})
            check(!slot(client,1,1,invalid) && !directory(client,1,1,invalid),"unsupported directory version");
    }
    using GetFavorite = bool(*)(void*, int, uint32_t*, uint32_t*, uint16_t*, uint16_t*, uint32_t*, uint32_t*);
    check(!symbol<int(*)(void*)>(dll,"SteamAPI_ISteamMatchmaking_GetFavoriteGameCount")(nullptr) &&
          !symbol<GetFavorite>(dll,"SteamAPI_ISteamMatchmaking_GetFavoriteGame")(
              nullptr,0,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr), "no offline favorite records");
    verifyOffline(**static_cast<const Methods* const*>(proxy),proxy);
    verifyOffline(flat,proxy);
    verifyOffline(flat,nullptr);
    check(progress()==0,"diagnostics disabled by default");
    observe(1);
    verifyOffline(**static_cast<const Methods* const*>(proxy),proxy);
    check((progress() & (1|2|4|16|64))==(1|2|4|16|64) && !(progress() & (8|32|128|256)), "offline list observations");
    observe(1);
    check(!progress(),"reset at session start");
    verifyForwarding(flat);
    check(progress()==(1|2|4|32|128|256|512),"only list activity and results below 100 rows");
    verifyDirectSockets(dll);
    check(!(progress() & (2048|4096)),"Internet observations do not conflate sockets and list delivery");
    observe(1);
    verifyDirectSockets(dll);
    check((progress() & (2048|4096))==(2048|4096),"IP connection attempt and handle");
    observe(0);
    check(!progress(),"observation disabled");
    FreeLibrary(dll);
    std::puts("PASS x64 Steam directory exports, legacy native accessors, offline defaults, opaque requests, callbacks and IP listen/connect dispatch");
}
