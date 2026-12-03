// Automatic sharing sends only the typed session outcome to the compiled HTTPS
// endpoint. Local diagnostic exports and the upstream crash report do not use it.
#pragma once

#include "gh_crash_delivery_view.h"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

#if defined(GH_NEXIA_CRASH_COLLECTION_ENDPOINT) || defined(GH_NEXIA_CRASH_COLLECTION_TEST)
#include "gh_session_outcome.h"
#include <optional>
#endif

namespace ghcollect {

inline constexpr size_t kMaxBody = 1024;

inline bool ConsentActive(uint64_t start, uint64_t now) noexcept
{
    return start && now >= start;
}

inline uint64_t ParseConsent(std::string_view record) noexcept
{
    constexpr std::string_view prefix = "nexia.crash-sharing/1\n";
    if (!record.starts_with(prefix)) return 0;
    record.remove_prefix(prefix.size());
    if (record.empty() || record.back() != '\n') return 0;
    record.remove_suffix(1);
    uint64_t value = 0;
    const auto end = record.data() + record.size();
    const auto parsed = std::from_chars(record.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end ? value : 0;
}

// Old builds removed the preference when the player turned sharing off. Only
// initialize a missing setting on a definitely new installation. A read failure
// or an ambiguous upgrade can never silently reverse a player's prior choice.
inline std::string InitialSharingRecord(bool preferenceMissing, bool onboardingMissing, uint64_t clock)
{
    if (!preferenceMissing || !onboardingMissing || !clock) return {};
    return "nexia.crash-sharing/1\n" + std::to_string(clock) + '\n';
}

#if defined(GH_NEXIA_CRASH_COLLECTION_ENDPOINT) || defined(GH_NEXIA_CRASH_COLLECTION_TEST)
// A Play attempt can fail before a guest exists. Its title is reduced to the
// same reviewed label used by guest sessions; there are no account or path fields.
inline std::optional<ghsession::Result> SteamSetupReport(uint32_t app, ghsession::Reason reason,
        uint64_t packageVersion, uint64_t now, bool sharing)
{
    if (!ghsession::IsSteamSetupFailure(reason)) return {};
    ghsession::Result result;
    result.packageVersion = packageVersion;
    result.title = ghsession::KnownTitle(app);
    result.reason = reason;
    result.outcome = ghsession::Outcome::LaunchFailed;
    result.recordedAtSeconds = now;
    result.shareArmed = sharing;
    return result;
}

constexpr bool Reportable(const ghsession::Result& report) noexcept
{
    using ghsession::Outcome;
    const auto outcome = report.outcome;
    if (ghsession::IsSteamSetupFailure(report.reason))
        return outcome == Outcome::LaunchFailed && report.phase == ghsession::Phase::Starting &&
            report.architecture == ghsession::Architecture::Unknown && !report.hasExitCode && !report.exitCode &&
            !report.exceptionCode && !report.missingApi && !report.launcherSite;
    return outcome == Outcome::Crash || outcome == Outcome::Interrupted || outcome == Outcome::LaunchFailed ||
           outcome == Outcome::RuntimeFailed || outcome == Outcome::ErrorExit ||
           (outcome == Outcome::Unknown && report.reason == ghsession::Reason::MissingExitEvidence);
}

inline constexpr uint64_t kFileTimeTicksPerSecond = 10000000;
inline constexpr size_t kPendingBytes = sizeof(uint64_t) + ghsession::CheckpointBytes + sizeof(uint32_t);

struct Pending {
    uint64_t consent;
    ghsession::Result report;

    bool Eligible(uint64_t activeConsent, uint64_t nowSeconds) const
    {
        return consent && consent == activeConsent && report.shareArmed && Reportable(report) &&
               report.recordedAtSeconds >= consent / kFileTimeTicksPerSecond &&
               ghsession::Recent(report, nowSeconds);
    }
};

inline std::string EncodePending(const Pending& pending)
{
    std::string record;
    for (unsigned shift = 0; shift < 64; shift += 8)
        record += static_cast<char>((pending.consent >> shift) & 0xff);
    record += ghsession::Checkpoint(pending.report);
    const uint32_t crc = ghzip::Crc32(reinterpret_cast<const uint8_t*>(record.data()), record.size());
    for (unsigned shift = 0; shift < 32; shift += 8)
        record += static_cast<char>((crc >> shift) & 0xff);
    return record;
}

inline std::optional<Pending> DecodePending(std::span<const uint8_t> bytes, uint64_t activeConsent,
                                            uint64_t nowSeconds)
{
    constexpr size_t checksum = kPendingBytes - sizeof(uint32_t);
    if (bytes.size() != kPendingBytes || ghzip::Crc32(bytes.data(), checksum) != ghzip::Rd32(bytes.data() + checksum))
        return std::nullopt;
    Pending pending{ghzip::Rd32(bytes.data()) | (uint64_t{ghzip::Rd32(bytes.data() + 4)} << 32), {}};
    if (!ghsession::Restore(bytes.subspan(sizeof(uint64_t), ghsession::CheckpointBytes), pending.report) ||
        !pending.Eligible(activeConsent, nowSeconds))
        return std::nullopt;
    return pending;
}

inline bool AcceptedReceipt(unsigned status, std::string_view requestId, std::string_view receipt)
{
    return (status == 201 || status == 200) && ValidReportId(requestId) && requestId == receipt;
}

#endif

struct Endpoint {
    std::wstring_view host, path;
    constexpr explicit operator bool() const noexcept { return !host.empty(); }
};

// The build supplies a single origin and route. Reject user-info, ports,
// queries, fragments and escaped separators before constructing the request.
constexpr Endpoint ParseEndpoint(std::wstring_view url) noexcept
{
    constexpr std::wstring_view scheme = L"https://";
    if (!url.starts_with(scheme) || url.size() > 254) return {};
    url.remove_prefix(scheme.size());
    const size_t slash = url.find(L'/');
    if (slash == std::wstring_view::npos || slash == 0 || slash + 1 == url.size()) return {};
    const auto host = url.substr(0, slash);
    const auto path = url.substr(slash);
    if (host.find(L'.') == std::wstring_view::npos || host.front() == L'.' || host.back() == L'.' ||
        host.find(L"..") != std::wstring_view::npos || path.find(L"//") != std::wstring_view::npos)
        return {};
    const auto alphanumeric = [](wchar_t c) constexpr {
        return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9');
    };
    for (wchar_t c : host)
        if (!alphanumeric(c) && c != L'.' && c != L'-') return {};
    for (wchar_t c : path)
        if (!alphanumeric(c) && c != L'/' && c != L'-' && c != L'_') return {};
    return {host, path};
}

} // namespace ghcollect

#ifdef GH_NEXIA_CRASH_COLLECTION_ENDPOINT
#include <string>
#include <windows.h>
#include <winhttp.h>

namespace ghcollect {

inline constexpr auto kEndpoint = ParseEndpoint(GH_NEXIA_CRASH_COLLECTION_ENDPOINT);
static_assert(static_cast<bool>(kEndpoint), "Crash sharing needs one HTTPS host and fixed path");

struct HttpHandle {
    HINTERNET handle;
    ~HttpHandle() { if (handle) WinHttpCloseHandle(handle); }
    HttpHandle(const HttpHandle&) = delete;
    HttpHandle& operator=(const HttpHandle&) = delete;
    explicit HttpHandle(HINTERNET value) noexcept : handle(value) {}
};

struct HttpResponse {
    DWORD status = 0;
    std::string receipt;
};

#ifdef GH_NEXIA_MEMORY_EXPERIMENT_SHARING
inline constexpr std::wstring_view kMemoryRoute = L"/v1/memory-experiments";
#endif

template<class Allowed>
inline HttpResponse PostPrivate(std::wstring_view route, std::string_view body, std::string_view id,
                                const Allowed& allowed, uint64_t permission, uint64_t submissionVersion = 0)
{
    const bool checkpoint = route == L"/v1/checkpoints";
    bool allowedRoute = checkpoint || route == kEndpoint.path;
#ifdef GH_NEXIA_MEMORY_EXPERIMENT_SHARING
    allowedRoute = allowedRoute || (route == kMemoryRoute && submissionVersion);
    if (submissionVersion && route != kMemoryRoute) return {};
#else
    if (submissionVersion) return {};
#endif
    if (!allowedRoute || body.empty() || body.size() > kMaxBody ||
        (!id.empty() && !ValidReportId(id)) || (!checkpoint && id.empty()) || !allowed(permission))
        return {};
    const std::wstring host(kEndpoint.host), path(route);
    const HttpHandle session(WinHttpOpen(L"Nexia-PC", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.handle || !WinHttpSetTimeouts(session.handle, 3000, 3000, 3000, 5000)) return {};
    const HttpHandle connection(WinHttpConnect(session.handle, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connection.handle) return {};
    const HttpHandle request(WinHttpOpenRequest(connection.handle, L"POST", path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              WINHTTP_FLAG_SECURE));
    if (!request.handle) return {};
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD autologon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    if (!WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable)) ||
        !WinHttpSetOption(request.handle, WINHTTP_OPTION_AUTOLOGON_POLICY, &autologon, sizeof(autologon)) ||
        !allowed(permission))
        return {};

    // Keep WinHTTP's normal certificate and hostname checks. No client
    // credentials or cookies are supplied, and a redirect cannot resend data.
    std::wstring headers = L"Content-Type: application/json\r\n";
    if (!id.empty()) {
        headers += L"X-Nexia-Report-ID: ";
        headers.append(id.begin(), id.end());
        headers += L"\r\n";
    }
#ifdef GH_NEXIA_MEMORY_EXPERIMENT_SHARING
    if (submissionVersion) {
        const auto version = ghsession::VersionString(submissionVersion);
        headers += L"X-Nexia-Package-Version: ";
        headers.append(version.begin(), version.end());
        headers += L"\r\n";
    }
#endif
    const auto bytes = static_cast<DWORD>(body.size());
    if (!allowed(permission) || !WinHttpSendRequest(request.handle, headers.c_str(), -1L, const_cast<char*>(body.data()), bytes, bytes, 0) ||
        !WinHttpReceiveResponse(request.handle, nullptr)) return {};
    HttpResponse response;
    DWORD size = sizeof(response.status);
    if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &response.status, &size, WINHTTP_NO_HEADER_INDEX))
        return {};
    wchar_t receipt[37]{};
    size = sizeof(receipt);
    if ((response.status == 200 || response.status == 201) &&
        WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CUSTOM, L"X-Nexia-Receipt", receipt, &size, WINHTTP_NO_HEADER_INDEX) &&
        size == 36 * sizeof(wchar_t) && !id.empty() && std::equal(id.begin(), id.end(), receipt))
        response.receipt = id;
    return response;
}

} // namespace ghcollect
#endif
