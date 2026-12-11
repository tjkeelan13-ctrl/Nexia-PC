// Flat numeric address helpers for the direct IP socket API. A Steam endpoint
// stores 16 network-order address bytes and a host-order port, packed to byte
// alignment. IPv4 occupies the last four bytes of an IPv4-mapped IPv6 address.
#pragma pack(push, 1)
struct GhSteamIPAddr {
    uint8_t bytes[16];
    uint16_t port;
};
#pragma pack(pop)
static_assert(sizeof(GhSteamIPAddr) == 18);
static constexpr uint8_t gh_ipv4_prefix[12] = {0,0,0,0,0,0,0,0,0,0,0xff,0xff};

__declspec(dllexport) void SteamAPI_SteamNetworkingIPAddr_Clear(GhSteamIPAddr* self) {
    *self = {};
}
__declspec(dllexport) void SteamAPI_SteamNetworkingIPAddr_SetIPv4(GhSteamIPAddr* self, uint32_t ip, uint16_t port) {
    memcpy(self->bytes, gh_ipv4_prefix, sizeof(gh_ipv4_prefix));
    for (int i = 0; i < 4; ++i) self->bytes[12+i] = uint8_t(ip >> (24-8*i));
    self->port = port;
}
__declspec(dllexport) void SteamAPI_SteamNetworkingIPAddr_SetIPv6(GhSteamIPAddr* self, const uint8_t* bytes, uint16_t port) {
    memmove(self->bytes, bytes, sizeof(self->bytes));
    self->port = port;
}
__declspec(dllexport) bool SteamAPI_SteamNetworkingIPAddr_IsIPv4(const GhSteamIPAddr* self) {
    return memcmp(self->bytes, gh_ipv4_prefix, sizeof(gh_ipv4_prefix)) == 0;
}
__declspec(dllexport) uint32_t SteamAPI_SteamNetworkingIPAddr_GetIPv4(const GhSteamIPAddr* self) {
    if (!SteamAPI_SteamNetworkingIPAddr_IsIPv4(self)) return 0;
    uint32_t ip = 0;
    for (int i = 12; i < 16; ++i) ip = (ip << 8) | self->bytes[i];
    return ip;
}
__declspec(dllexport) void SteamAPI_SteamNetworkingIPAddr_SetIPv6LocalHost(GhSteamIPAddr* self, uint16_t port) {
    *self = {};
    self->bytes[15] = 1;
    self->port = port;
}
__declspec(dllexport) bool SteamAPI_SteamNetworkingIPAddr_IsIPv6AllZeros(const GhSteamIPAddr* self) {
    static constexpr uint8_t zeros[16]{};
    return memcmp(self->bytes, zeros, sizeof(zeros)) == 0;
}
__declspec(dllexport) bool SteamAPI_SteamNetworkingIPAddr_IsLocalHost(const GhSteamIPAddr* self) {
    static constexpr uint8_t loopback[16] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1};
    return memcmp(self->bytes, loopback, sizeof(loopback)) == 0 || SteamAPI_SteamNetworkingIPAddr_GetIPv4(self) == 0x7f000001u;
}
__declspec(dllexport) bool SteamAPI_SteamNetworkingIPAddr_IsEqualTo(const GhSteamIPAddr* self, const GhSteamIPAddr* other) {
    return memcmp(self, other, sizeof(*self)) == 0;
}

__declspec(dllexport) bool SteamAPI_SteamNetworkingIPAddr_ParseString(GhSteamIPAddr* self, const char* text) {
    if (!self || !text || !*text) return false;
    const bool bracketed = *text == '[';
    const char* begin = text + (bracketed ? 1 : 0);
    const char* end;
    if (bracketed) {
        end = strchr(begin, ']');
        if (!end || (end[1] && end[1] != ':')) return false;
    } else {
        // One colon separates an IPv4 address and port. Multiple colons
        // belong to a bare IPv6 address, for which the default port is zero.
        const char* colon = strchr(begin, ':');
        end = colon && !strchr(colon+1, ':') ? colon : begin + strlen(begin);
    }
    const char* suffix = end + (bracketed ? 1 : 0);
    unsigned port = 0;
    if (*suffix) {
        if (*suffix++ != ':' || !*suffix) return false;
        for (; *suffix; ++suffix) {
            if (*suffix < '0' || *suffix > '9') return false;
            port = port * 10 + unsigned(*suffix - '0');
            if (port > 65535) return false;
        }
    }
    char host[INET6_ADDRSTRLEN]{};
    const auto length = size_t(end - begin);
    if (!length || length >= sizeof(host)) return false;
    memcpy(host, begin, length);
    GhSteamIPAddr address{};
    if (!bracketed && InetPtonA(AF_INET, host, address.bytes + 12) == 1) {
        memcpy(address.bytes, gh_ipv4_prefix, sizeof(gh_ipv4_prefix));
    } else if (InetPtonA(AF_INET6, host, address.bytes) != 1) {
        return false;
    }
    address.port = uint16_t(port);
    *self = address;
    return true;
}

__declspec(dllexport) void SteamAPI_SteamNetworkingIPAddr_ToString(const GhSteamIPAddr* self, char* buf, size_t cap, bool withPort) {
    if (!buf || !cap) return;
    buf[0] = 0;
    const bool v4 = SteamAPI_SteamNetworkingIPAddr_IsIPv4(self);
    char host[INET6_ADDRSTRLEN]{};
    if (!InetNtopA(v4 ? AF_INET : AF_INET6, self->bytes + (v4 ? 12 : 0), host, sizeof(host))) return;
    if (withPort) snprintf(buf, cap, v4 ? "%s:%u" : "[%s]:%u", host, unsigned(self->port));
    else snprintf(buf, cap, "%s", host);
}

__declspec(dllexport) bool SteamAPI_ISteamNetworkingUtils_SteamNetworkingIPAddr_ParseString(void*, GhSteamIPAddr* self, const char* text) {
    return SteamAPI_SteamNetworkingIPAddr_ParseString(self, text);
}
__declspec(dllexport) void SteamAPI_ISteamNetworkingUtils_SteamNetworkingIPAddr_ToString(void*, const GhSteamIPAddr* self, char* buf, size_t cap, bool withPort) {
    SteamAPI_SteamNetworkingIPAddr_ToString(self, buf, cap, withPort);
}
