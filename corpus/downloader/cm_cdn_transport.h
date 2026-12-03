#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ghdl {

// Owns one session and at most one host connection for a single download.
// Individual requests still complete synchronously on the acquisition thread.
template<class Transport>
class CdnConnection {
public:
    explicit CdnConnection(Transport& transport) : transport_(transport) {}
    CdnConnection(const CdnConnection&) = delete;
    CdnConnection& operator=(const CdnConnection&) = delete;
    ~CdnConnection() { reset(); }

    std::vector<uint8_t> get(const std::wstring& host, const std::wstring& path) {
        if (connection_ && host != host_) {
            closeConnection();
        }
        if (!session_) {
            session_ = transport_.openSession();
            if (!session_) return {};
        }
        if (!connection_) {
            host_ = host;
            connection_ = transport_.connect(session_, host);
            if (!connection_) {
                reset();
                return {};
            }
        }
        auto bytes = transport_.get(connection_, path);
        // A stalled or broken pooled connection must not poison the retry.
        if (bytes.empty()) reset();
        return bytes;
    }

private:
    using Handle = typename Transport::Handle;
    Transport& transport_;
    Handle session_{};
    Handle connection_{};
    std::wstring host_;

    void closeConnection() {
        if (connection_) transport_.close(connection_);
        connection_ = {};
    }
    void reset() {
        closeConnection();
        if (session_) transport_.close(session_);
        session_ = {};
    }
};

template<class Get, class Cancel>
std::vector<uint8_t> cdn_get_with_retry(const std::vector<std::string>& servers, Get get, Cancel cancelled) {
    unsigned attempts = 0;
    for (const auto& host : servers) {
        if (host.empty()) continue;
        for (unsigned onHost = 0; onHost < 2; ++onHost) {
            if (attempts == 8 || cancelled()) return {};
            ++attempts;
            auto bytes = get(host);
            if (!bytes.empty()) return bytes;
        }
    }
    return {};
}

} // namespace ghdl
