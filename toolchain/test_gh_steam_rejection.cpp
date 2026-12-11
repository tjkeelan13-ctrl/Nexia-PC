// Compile the production provider in this fixture process only. Its CM peer
// and all credentials are synthetic. No Steam service or user's storage is used.
#include "../corpus/addons/steam/steam_addon.cpp"
#include <cassert>
#include <thread>

static unsigned rejections = 0, qrFrames = 0;
static int CancelQr(const wchar_t*, const uint8_t*, int, const wchar_t*, const wchar_t*)
{
    ++qrFrames;
    return 1;
}

// Supply the response on an already established local encrypted channel.
// Every byte sent has the same framing and authentication as login_token().
static bool TryLogon(const Cred& session, const ghdl::Bytes& response, uint32_t message = ghdl::EMsg_ClientLogOnResponse, bool authenticated = true)
{
    using namespace ghdl;
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(listener != INVALID_SOCKET && bind(listener, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
    int len = sizeof(addr);
    assert(listen(listener, 1) == 0 && getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
    std::thread server([&] {
        CmClient peer;
        peer.s = accept(listener, nullptr, nullptr);
        assert(peer.s != INVALID_SOCKET && CmClient::socket_timeouts(peer.s, 2000));
        peer.secured = true; peer.authenticatedChannel = authenticated; // both peers use their synthetic, zero-initialized test key
        Bytes sent;
        SteamMsg req;
        assert(peer.recv_dec(sent) && parse_frame(sent.data(), sent.size(), req) && req.emsg == EMsg_ClientLogon);
        assert(peer.send_enc(build_proto_frame(message, {}, response)));
        closesocket(peer.s);
    });
    CmClient client;
    client.s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    assert(client.s != INVALID_SOCKET && CmClient::socket_timeouts(client.s, 2000));
    assert(connect(client.s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
    client.secured = true; client.authenticatedChannel = authenticated;
    assert(!client.login_token(session.sid, session.token, session.account));
    closesocket(client.s);
    server.join();
    closesocket(listener);
    return client.rejectedCurrentLogin;
}

static bool Current(const Cred& expected)
{
    Cred actual;
    const bool same = CredRead(actual) && actual.sid == expected.sid &&
                      actual.account == expected.account && actual.token == expected.token;
    Scrub(actual.token);
    return same;
}

int wmain(int argc, wchar_t** argv)
{
    assert(argc == 2 && CreateDirectoryW(argv[1], nullptr));
    WSADATA wsa{};
    assert(WSAStartup(MAKEWORD(2,2), &wsa) == 0);
    GhHostApi host{};
    host.size = sizeof(host); host.abi = GH_ADDON_ABI; host.localState = argv[1];
    host.signInScreen = CancelQr;
    host.steamSessionRejected = [] {
        ++rejections;
        assert(GetFileAttributesW((g_ls + ghconsolelogin::kQrRequiredFile).c_str()) != INVALID_FILE_ATTRIBUTES);
        // An independently loaded DLL has a different mutex. Its path-based
        // atomic replacement must also be excluded while the old object is retired.
        assert(!WritePrivateFileAtomic(g_ls + L"gh_cred.txt","fixture\n42\nnot-a-real-session\n"));
    };
    GhAddonApi api{}; api.size = sizeof(api);
    assert(GhAddonInit(&host, GH_ADDON_ABI, &api) == 0 && GH_ADDON_HAS(&api, reportsSteamSessionRejection));
    const Cred old{"fixture", "invalid-fixture-old", 42}, fresh{"fixture", "invalid-fixture-fresh", 42};
    assert(CredWrite(old));
    assert(!TryLogon(old,{8,84}) && !TryLogon(old,{8,34}) && !TryLogon(old,{8,15}));
    assert(!TryLogon(old,{8,26,128}) && !TryLogon(old,{8,26,8,5})); // incomplete / ambiguous logon body
    assert(!TryLogon(old,{8,27},ghdl::EMsg_ClientLicenseList)); // not a logon response
    assert(!TryLogon(old,{8,5},ghdl::EMsg_ClientLogOnResponse,false));
    assert(rejections == 0 && Current(old));
    uint8_t key[32]{}, right[16]{}, different[16]{1};
    ghdl::Bytes encoded, decoded;
    assert(ghdl::sym_encrypt_hmac(key,right,{8,26},encoded));
    assert(ghdl::sym_decrypt_hmac(key,right,encoded,decoded) && (decoded == ghdl::Bytes{8,26}));
    decoded.clear();
    assert(!ghdl::sym_decrypt_hmac(key,different,encoded,decoded) && decoded.empty());

    assert(CredWrite(fresh)); // same Steam ID, different token
    assert(!TryLogon(old,{8,5}) && Current(fresh) && rejections == 0);
    assert(PublishLibraryFile(g_ls + L"gh_owned_library.cache",ghdl::owned_library_header(42) + "123\tFixture\n"));
    assert(PublishLibraryFile(g_ls + L"gh_owned.txt","123\tFixture\n"));
    wchar_t label[128]{};
    assert(api.beginLibrarySession(label,128,0) == 1);
    assert(TryLogon(fresh,{8,126}) && rejections == 1);
    assert(GetFileAttributesW((g_ls + L"gh_cred.txt").c_str()) == INVALID_FILE_ATTRIBUTES);
    assert(GetFileAttributesW((g_ls + L"gh_owned_library.cache").c_str()) == INVALID_FILE_ATTRIBUTES);
    assert(GetFileAttributesW((g_ls + L"gh_owned.txt").c_str()) == INVALID_FILE_ATTRIBUTES);
    api.enumerate(nullptr, [](void*, const GhAddonRow*) { assert(false); });
    assert(!api.account(label,128));

    // Simulate an older component restoring its stale working file after a
    // restart. Only an approved replacement may remove the persistent marker.
    assert(WriteFileBytes(g_ls + L"gh_cred.txt","fixture\n42\ninvalid-fixture-fresh\n"));
    assert(!api.beginLibrarySession(label,128,0) && qrFrames == 1 && !api.account(label,128));
    assert(!RejectCurrentSession(fresh.sid,fresh.token,fresh.account) && rejections == 1);
    const Cred next{"other", "invalid-fixture-next", 43};
    assert(CredWrite(next) && Current(next));
    assert(GetFileAttributesW((g_ls + ghconsolelogin::kQrRequiredFile).c_str()) == INVALID_FILE_ATTRIBUTES);
    assert(!TryLogon(fresh,{8,77}) && Current(next) && rejections == 1);
    // A sharing violation can leave the old file present. The durable marker
    // still prevents opening that file, and a fresh approval can replace it.
    HANDLE reader = CreateFileW((g_ls + L"gh_cred.txt").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(reader != INVALID_HANDLE_VALUE && TryLogon(next,{8,77}));
    assert(rejections == 2 && !api.account(label,128));
    assert(GetFileAttributesW((g_ls + L"gh_cred.txt").c_str()) != INVALID_FILE_ATTRIBUTES);
    assert(CloseHandle(reader) && CredWrite(old) && Current(old));
    assert(api.signOut());
    assert(RemoveDirectoryW(argv[1]));
    WSACleanup();
    puts("Steam explicit rejection, account replacement, offline preservation and required QR passed");
}
