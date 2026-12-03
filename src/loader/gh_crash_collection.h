// Opt-in sharing sends only the typed session outcome to the compiled HTTPS
// endpoint. Local diagnostic exports and the upstream crash report do not use it.
#pragma once

#include <charconv>
#include <cstdint>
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

#if defined(GH_NEXIA_CRASH_COLLECTION_ENDPOINT) || defined(GH_NEXIA_CRASH_COLLECTION_TEST)
constexpr bool Reportable(const ghsession::Result& report) noexcept
{
    using ghsession::Outcome;
    const auto outcome = report.outcome;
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

// The caller serializes disk access and updates the slot only after a durable
// write. The ticket prevents an older completion from deleting a replacement.
class DeliverySlot {
public:
    struct Attempt {
        Pending pending;
        uint64_t ticket;
    };

    bool HasNewerOrSame(const Pending& candidate) const
    {
        return pending_ && pending_->consent == candidate.consent &&
               (pending_->report.recordedAtSeconds > candidate.report.recordedAtSeconds ||
                ghsession::Checkpoint(pending_->report) == ghsession::Checkpoint(candidate.report));
    }

    bool PendingExpired(uint64_t consent, uint64_t nowSeconds) const
    {
        return pending_ && !pending_->Eligible(consent, nowSeconds);
    }

    void Replace(std::optional<Pending> next)
    {
        pending_ = next;
        ++ticket_;
    }

    std::optional<Attempt> Begin(uint64_t consent, uint64_t nowSeconds)
    {
        if (!pending_ || inFlight_ || attempted_ == ticket_ || !pending_->Eligible(consent, nowSeconds))
            return std::nullopt;
        inFlight_ = attempted_ = ticket_;
        return Attempt{*pending_, ticket_};
    }

    bool End(uint64_t ticket, bool accepted)
    {
        if (!inFlight_ || ticket != inFlight_) return false;
        inFlight_ = 0;
        if (!accepted || ticket != ticket_) return false;
        Replace(std::nullopt);
        return true;
    }

private:
    std::optional<Pending> pending_;
    uint64_t ticket_ = 0, inFlight_ = 0, attempted_ = 0;
};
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

inline bool Post(std::string& body, bool (*allowed)(uint64_t) noexcept, uint64_t consent)
{
    if (body.empty() || body.size() > kMaxBody || !allowed(consent)) return false;
    const std::wstring host(kEndpoint.host), path(kEndpoint.path);
    const HttpHandle session(WinHttpOpen(L"Nexia-PC", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.handle || !WinHttpSetTimeouts(session.handle, 3000, 3000, 3000, 5000)) return false;
    const HttpHandle connection(WinHttpConnect(session.handle, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connection.handle) return false;
    const HttpHandle request(WinHttpOpenRequest(connection.handle, L"POST", path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              WINHTTP_FLAG_SECURE));
    if (!request.handle) return false;
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD autologon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    if (!WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable)) ||
        !WinHttpSetOption(request.handle, WINHTTP_OPTION_AUTOLOGON_POLICY, &autologon, sizeof(autologon)) ||
        !allowed(consent))
        return false;

    // Keep WinHTTP's normal certificate and hostname checks. No client
    // credentials or cookies are supplied, and a redirect cannot resend data.
    const auto bytes = static_cast<DWORD>(body.size());
    if (!WinHttpSendRequest(request.handle, L"Content-Type: application/json\r\n", -1L,
                            body.data(), bytes, bytes, 0) || !WinHttpReceiveResponse(request.handle, nullptr))
        return false;
    DWORD status = 0, size = sizeof(status);
    return WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) &&
           status >= 200 && status < 300;
}

} // namespace ghcollect
#endif
