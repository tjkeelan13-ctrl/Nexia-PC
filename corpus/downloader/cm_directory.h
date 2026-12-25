// Discover public Steam connection managers on the console.
#pragma once
#include "../../src/loader/gh_json.h"
#include <algorithm>
#include <string_view>
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace ghdl {
struct CmEndpoint {
    std::string host, port;
    bool websocket = false;
};
constexpr size_t CmDirectoryLimit = 256 * 1024;

// WebSockets rely on WinHTTP validating the certificate for the selected
// hostname. Never let an unrelated HTTPS origin become a sign-in server.
inline bool IsCmWebSocketHost(std::string_view host)
{
    const auto matches = [&](std::string_view suffix) {
        return host.size() > suffix.size() && host.substr(host.size() - suffix.size()) == suffix;
    };
    return matches(".steamserver.net") || matches(".steampowered.com");
}

inline bool ParseCmEndpoint(std::string_view address, CmEndpoint& out, bool websocket = false)
{
    if (address.empty() || address.size() > 260) return false;
    const auto colon = address.rfind(':');
    if (colon == address.npos) return false;
    auto host = address.substr(0, colon);
    const auto port = address.substr(colon + 1);
    if (host.empty() || port.empty() || port.size() > 5) return false;
    unsigned number = 0;
    for (char c : port) {
        if (c < '0' || c > '9') return false;
        number = number * 10 + unsigned(c - '0');
    }
    if (number == 0 || number > 65535 || (websocket && number != 443)) return false;
    if (host.front() == '[' && host.back() == ']' && host.size() >= 4) {
        host = host.substr(1, host.size() - 2);
        if (websocket || host.find(':') == host.npos ||
            host.find_first_not_of("0123456789abcdefABCDEF:.") != host.npos) return false;
    } else {
        if (host.size() > 253 ||
            host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.") != host.npos)
            return false;
        for (auto rest = host; ; ) {
            const auto dot = rest.find('.');
            const auto label = rest.substr(0, dot);
            if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-') return false;
            if (dot == rest.npos) break;
            rest.remove_prefix(dot + 1);
        }
    }
    std::string name(host);
    for (char& c : name) if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
    if (websocket && !IsCmWebSocketHost(name)) return false;
    out = {std::move(name), std::to_string(number), websocket};
    return true;
}

inline bool IsCmWebSocketEndpoint(const CmEndpoint& endpoint)
{
    CmEndpoint parsed;
    return endpoint.websocket && endpoint.port == "443" && endpoint.host.size() <= 253 &&
           ParseCmEndpoint(endpoint.host + ":443", parsed, true);
}

inline std::vector<CmEndpoint> CmDirectoryEndpoints(const std::string& body)
{
    std::vector<CmEndpoint> out;
    ghjson::Value doc;
    std::string error;
    if (body.size() > CmDirectoryLimit || !ghjson::Parse(body, doc, error)) return out;
    const auto* response = doc.get("response");
    if (!response) return out;
    const auto* success = response->get("success");
    const auto* result = response->get("result");
    if ((!success && !result) || (result && (!result->isInt || result->i != 1)) ||
        (success && !(success->isBool() ? success->b : success->isInt && success->i == 1))) return out;

    // Reserve space for each transport even when a legacy response lists
    // hundreds of TCP servers before any WebSocket servers.
    size_t tcpCount = 0, wsCount = 0;
    const auto add = [&](const ghjson::Value* address, bool websocket) {
        size_t& count = websocket ? wsCount : tcpCount;
        CmEndpoint entry;
        if (count == 64 || !address || !address->isStr() || !ParseCmEndpoint(address->s, entry, websocket)) return;
        const auto seen = [&](const CmEndpoint& other) {
            return entry.websocket == other.websocket && entry.host == other.host && entry.port == other.port;
        };
        if (std::any_of(out.begin(), out.end(), seen)) return;
        out.push_back(std::move(entry));
        ++count;
    };
    const auto* servers = response->get("serverlist");
    if (servers && servers->isArr()) {
        for (const auto& item : servers->arr) {
            if (!success) { add(&item, false); continue; } // GetCMList
            const auto* type = item.get("type");
            const auto* realm = item.get("realm");
            if (!type || !type->isStr() || (realm && (!realm->isStr() || realm->s != "steamglobal"))) continue;
            if (type->s == "netfilter" || type->s == "websockets")
                add(item.get("endpoint"), type->s == "websockets");
        }
    }
    if (!success) {
        const auto* websockets = response->get("serverlist_websockets");
        if (websockets && websockets->isArr())
            for (const auto& item : websockets->arr) add(&item, true);
    }
    return out;
}

template<class Connect, class Cancel>
bool TryCmEndpoints(const std::vector<CmEndpoint>& candidates, Connect connect, Cancel cancelled)
{
    const size_t limit = (std::min)(candidates.size(), size_t{4});
    for (size_t i = 0; i < limit && !cancelled(); ++i)
        if (connect(candidates[i])) return true;
    return false;
}

#ifdef _WIN32
inline std::vector<CmEndpoint> ReadCmDirectory(bool legacy = false)
{
    struct Handle {
        HINTERNET value;
        ~Handle() { if (value) WinHttpCloseHandle(value); }
    };
    const Handle session{WinHttpOpen(L"Nexia PC", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.value || !WinHttpSetTimeouts(session.value, 5000, 5000, 6000, 6000)) return {};
    const Handle server{WinHttpConnect(session.value, L"api.steampowered.com", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!server.value) return {};
    const wchar_t* path = legacy ? L"/ISteamDirectory/GetCMList/v1/?cellid=0&format=json"
                                 : L"/ISteamDirectory/GetCMListForConnect/v1/?cellid=0&maxcount=32&format=json";
    const Handle request{WinHttpOpenRequest(server.value, L"GET", path,
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!request.value || !WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)) ||
        !WinHttpSendRequest(request.value, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request.value, nullptr)) return {};
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) || status != 200) return {};
    char buffer[8192];
    std::string body;
    for (;;) {
        DWORD count = 0;
        if (!WinHttpReadData(request.value, buffer, sizeof(buffer), &count) || body.size() + count > CmDirectoryLimit) return {};
        if (!count) return CmDirectoryEndpoints(body);
        body.append(buffer, count);
    }
}
#endif
} // namespace ghdl
