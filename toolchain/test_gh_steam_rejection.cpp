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

// Feed synthetic service replies through the real job matcher and QR encoder.
// Reuse the encrypted loopback peer for both message shapes. No Steam request
// leaves the process and the QR contents are inert test strings.
static void TestQrMessages(bool direct)
{
    using namespace ghdl;
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof(addr);
    assert(listener != INVALID_SOCKET && bind(listener, reinterpret_cast<sockaddr*>(&addr), len) == 0);
    assert(listen(listener, 1) == 0 && getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
    CmClient client;
    CmConnectionCleanup cleanup{client};
    client.s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    assert(client.s != INVALID_SOCKET && CmClient::socket_timeouts(client.s, 2500));
    assert(connect(client.s, reinterpret_cast<sockaddr*>(&addr), len) == 0);
    CmClient peer;
    CmConnectionCleanup other{peer};
    peer.s = accept(listener, nullptr, nullptr);
    closesocket(listener);
    assert(peer.s != INVALID_SOCKET && CmClient::socket_timeouts(peer.s, 2500));
    peer.secured = peer.authenticatedChannel = client.secured = client.authenticatedChannel = true;
    client.directQr = direct;
    auto take = [&](uint32_t emsg) {
        SteamMsg msg;
        Bytes packet;
        assert(peer.recv_dec(packet) && parse_frame(packet.data(), packet.size(), msg) && msg.emsg == emsg);
        return msg;
    };
    assert(client.hello());
    const auto hello = take(EMsg_ClientHello);
    Bytes version;
    pb_u32(version, 1, CmClient::Protocol);
    assert(hello.body == version);
    if (!direct) {
        assert(peer.send_enc(build_proto_frame(EMsg_ClientLogOnResponse, {}, {8, 1})));
        assert(client.login_anon());
        assert(take(EMsg_ClientLogon).steamid == ANON_STEAMID);
    }
    auto reply = [&](unsigned job, const Bytes& body, int result = 1) {
        Bytes h;
        pb_fix64(h, 11, job);
        pb_u32(h, 13, result);
        assert(peer.send_enc(build_proto_frame(EMsg_ServiceMethodResponse, h, body)));
    };
    auto method = direct ? EMsg_ServiceMethodCallFromClientNonAuthed : EMsg_ServiceMethodCallFromClient;
    CmClient::QrSession qs;
    Bytes begin;
    pb_u64(begin, 1, 42); pb_str(begin, 2, "fixture-one"); pb_bytes(begin, 3, {1,2});
    reply(999, {}, 2); // an unrelated response must not supply our challenge
    reply(1, begin);
    assert(client.qr_begin("fixture", qs) == 1 && qs.client_id == 42 && qs.url == "fixture-one");
    const auto sent = take(method);
    assert(sent.jt == 1 && sent.jobname == "Authentication.BeginAuthSessionViaQR#1");
    assert(sent.steamid == (direct ? 0 : ANON_STEAMID));
    std::vector<uint8_t> pixels;
    int size = 0;
    assert(QrMatrix(qs.url, pixels, size) && size > 0 && pixels.size() == size_t(size * size));
    const auto first = pixels;
    Bytes rotation;
    pb_u64(rotation, 1, 56); pb_str(rotation, 2, "fixture-two"); pb_bool(rotation, 5, true);
    reply(2, rotation);
    bool remote = false, rotated = false;
    std::string token, account;
    assert(client.qr_poll(qs, remote, rotated, token, account) == 1);
    assert(remote && rotated && token.empty() && account.empty() && qs.client_id == 56);
    assert(qs.request_id == (Bytes{1,2}) && QrMatrix(qs.url, pixels, size) && pixels != first);
    assert(take(method).jobname == "Authentication.PollAuthSessionStatus#1");
    reply(3, {}, 84);
    assert(client.qr_poll(qs, remote, rotated, token, account) == 84);
    Bytes expected;
    pb_u64(expected, 1, 56); pb_bytes(expected, 2, {1,2});
    assert(take(method).body == expected);
    reply(4, {8, 7, 18, 1, 'x'}); // no request ID, not pollable
    assert(client.qr_begin("fixture", qs) == -2);
    take(method);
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
    TestQrMessages(false);
    TestQrMessages(true);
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
