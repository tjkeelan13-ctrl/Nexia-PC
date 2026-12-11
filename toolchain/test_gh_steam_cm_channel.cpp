// Exercise the same TCP/channel failover used by the add-on, on loopback only.
// The synthetic peer exchanges the public handshake messages without logging in.
#define NOMINMAX
#include "cm_downloader.h"
#include <cassert>
#include <thread>

using namespace ghdl;

struct Listener {
    SOCKET socketHandle;
    CmEndpoint endpoint;

    explicit Listener(bool listening = true) {
        socketHandle=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        assert(socketHandle!=INVALID_SOCKET);
        sockaddr_in addr{};
        addr.sin_family=AF_INET;
        addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        assert(bind(socketHandle,(sockaddr*)&addr,sizeof(addr))==0);
        if (listening) assert(listen(socketHandle,1)==0);
        int len=sizeof(addr);
        assert(getsockname(socketHandle,(sockaddr*)&addr,&len)==0);
        endpoint={"127.0.0.1",std::to_string(ntohs(addr.sin_port))};
    }
    ~Listener() { closesocket(socketHandle); }
    SOCKET accept_client() const {
        const SOCKET peer=accept(socketHandle,nullptr,nullptr);
        assert(peer!=INVALID_SOCKET && CmClient::socket_timeouts(peer,12000));
        return peer;
    }
};

static void expect_remote_close(SOCKET s) {
    char byte=0;
    const int n=recv(s,&byte,1,0);
    assert(n==0 || (n==SOCKET_ERROR && WSAGetLastError()==WSAECONNRESET));
    closesocket(s);
}

static void handshake_reply(SOCKET s, bool success) {
    CmClient peer; peer.s=s;
    Bytes request=make_nonproto_hdr(EMsg_ChannelEncryptRequest);
    const uint8_t parameters[]{1,0,0,0,1,0,0,0}; // version 1, public universe
    request.insert(request.end(),parameters,parameters+sizeof(parameters));
    request.resize(request.size()+16,0x42); // synthetic challenge
    assert(peer.send_message(request));
    Bytes packet;
    assert(peer.recv_message(packet));
    SteamMsg response;
    assert(parse_frame(packet.data(),packet.size(),response) &&
           response.emsg==EMsg_ChannelEncryptResponse && response.body.size()==144);
    uint32_t version=0, keySize=0, checksum=0, reserved=1;
    memcpy(&version,response.body.data(),4);
    memcpy(&keySize,response.body.data()+4,4);
    memcpy(&checksum,response.body.data()+136,4);
    memcpy(&reserved,response.body.data()+140,4);
    assert(version==1 && keySize==128 && reserved==0 &&
           checksum==crc32(0,response.body.data()+8,keySize));

    Bytes result=make_nonproto_hdr(EMsg_ChannelEncryptResult);
    // The second candidate's message is complete on the wire but does not
    // contain the four-byte result. The fourth sends a normal success.
    result.insert(result.end(),parameters,parameters+(success?4:1));
    assert(peer.send_message(result));
}

static void test_failover() {
    Listener refused(false), truncated, silent, good;
    // The non-listening socket reserves this local port through the test.
    std::vector<CmEndpoint> endpoints{refused.endpoint,truncated.endpoint,silent.endpoint,good.endpoint};
    endpoints.back().host="localhost";
    std::thread server([&] {
        const SOCKET bad=truncated.accept_client();
        fputs("Loopback peer accepted the truncated-result case\n",stderr);
        handshake_reply(bad,false);
        expect_remote_close(bad);

        const SOCKET stalled=silent.accept_client();
        fputs("Loopback peer accepted the deadline case\n",stderr);
        expect_remote_close(stalled); // the real add-on's six-second channel deadline

        const SOCKET valid=good.accept_client();
        fputs("Loopback peer accepted the hostname and successful handshake case\n",stderr);
        handshake_reply(valid,true);
        expect_remote_close(valid);
    });
    CmClient client;
    const auto start=GetTickCount64();
    assert(client.try_channels(endpoints));
    const auto elapsed=GetTickCount64()-start;
    assert(elapsed>=5900 && elapsed<20000);
    assert(client.secured && client.s!=INVALID_SOCKET);
    for (int option : {SO_RCVTIMEO,SO_SNDTIMEO}) {
        DWORD ms=0; int length=sizeof(ms);
        assert(getsockopt(client.s,SOL_SOCKET,option,(char*)&ms,&length)==0 && ms==25000);
    }
    closesocket(client.s);
    server.join();
    // A failed attempt must leave the caller with nothing to log in or close.
    CmClient offline;
    assert(!offline.try_channels({refused.endpoint}) && offline.s==INVALID_SOCKET && !offline.secured);
}

int main() {
    WSADATA wsa{};
    assert(WSAStartup(MAKEWORD(2,2),&wsa)==0);
    g_logFn=[](const char* s) { fprintf(stderr,"%s\n",s); };
    g_logBudget=32;
    test_failover();
    WSACleanup();
    puts("Local Steam CM failover, channel response, timeout, cleanup and success passed");
}
