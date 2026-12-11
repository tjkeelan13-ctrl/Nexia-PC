// Standalone experiment with Windows resolver semantics for numeric and local names.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cassert>
#include <initializer_list>
#include <cstdio>
int main() {
    WSADATA data;
    assert(WSAStartup(MAKEWORD(2,2), &data) == 0);
    for (auto host : {L"127.0.0.1", L"localhost"}) {
        for (bool withTimeout : {false, true}) {
            ADDRINFOEXW hints{}; hints.ai_socktype = SOCK_STREAM; hints.ai_protocol = IPPROTO_TCP;
            PADDRINFOEXW result = nullptr;
            timeval timeout{3,0};
            int code = GetAddrInfoExW(host, L"27100", NS_DNS, nullptr, &hints, &result, withTimeout ? &timeout : nullptr, nullptr, nullptr, nullptr);
            std::printf("Numeric %d, synchronous timeout %d, Windows resolver result %d\n", host[0] == L'1', int(withTimeout), code);
            if (result) FreeAddrInfoExW(result);
        }
    }
    WSACleanup();
}
