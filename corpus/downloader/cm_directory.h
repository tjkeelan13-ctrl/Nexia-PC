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
};
constexpr size_t CmDirectoryLimit = 256 * 1024;

inline bool ParseCmEndpoint(std::string_view address, CmEndpoint& out)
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
    if (number == 0 || number > 65535) return false;
    if (host.front() == '[' && host.back() == ']' && host.size() >= 4) {
        host = host.substr(1, host.size() - 2);
        if (host.find(':') == host.npos ||
            host.find_first_not_of("0123456789abcdefABCDEF:.") != host.npos) return false;
    } else if (host.size() > 253 ||
               host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.") != host.npos) {
        return false;
    }
    out = {std::string(host), std::to_string(number)};
    return true;
}

inline std::vector<CmEndpoint> CmDirectoryEndpoints(const std::string& body)
{
    std::vector<CmEndpoint> out;
    ghjson::Value doc;
    std::string error;
    if (body.size() > CmDirectoryLimit || !ghjson::Parse(body, doc, error)) return out;
    const auto* response = doc.get("response");
    if (!response) return out;
    const auto* result = response->get("result");
    const auto* servers = response->get("serverlist");
    if (!result || !result->isInt || result->i != 1 || !servers || !servers->isArr()) return out;
    for (const auto& item : servers->arr) {
        CmEndpoint entry;
        if (!item.isStr() || !ParseCmEndpoint(item.s, entry)) continue;
        const auto seen = [&](const CmEndpoint& other) { return entry.host == other.host && entry.port == other.port; };
        if (std::none_of(out.begin(), out.end(), seen)) out.push_back(std::move(entry));
        if (out.size() == 128) break;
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
inline std::vector<CmEndpoint> ReadCmDirectory()
{
    struct Handle {
        HINTERNET value;
        ~Handle() { if (value) WinHttpCloseHandle(value); }
    };
    const Handle session{WinHttpOpen(L"Nexia PC", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.value || !WinHttpSetTimeouts(session.value, 5000, 5000, 6000, 6000)) return {};
    const Handle server{WinHttpConnect(session.value, L"api.steampowered.com", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!server.value) return {};
    const Handle request{WinHttpOpenRequest(server.value, L"GET", L"/ISteamDirectory/GetCMList/v1/?cellid=0&format=json",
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
