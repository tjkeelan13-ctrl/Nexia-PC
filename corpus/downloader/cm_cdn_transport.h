#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ghdl {

// For bounded depot responses with Content-Length, WinHTTP can fill the final
// chunk buffer directly. Keep individual reads bounded so slow transfers
// continue to check the acquisition's cancellation flag between reads.
template<class Read>
std::vector<uint8_t> read_sized_chunk(size_t length, size_t limit, Read read) {
    if (!length || length > limit) return {};
    std::vector<uint8_t> body(length);
    size_t offset = 0;
    constexpr size_t block = 64 * 1024;
    while (offset < length) {
        const size_t remaining = length - offset;
        const size_t capacity = remaining < block ? remaining : block;
        const auto count = read(body.data() + offset, capacity);
        if (count <= 0 || static_cast<size_t>(count) > capacity) return {};
        offset += static_cast<size_t>(count);
    }
    // Reject an overlong response or read error just as we reject an early EOF.
    uint8_t extra;
    if (read(&extra, 1) != 0) return {};
    return body;
}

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
std::vector<uint8_t> cdn_get_with_retry(const std::vector<std::string>& servers, Get get, Cancel cancelled,
                                        size_t startHost = 0) {
    unsigned attempts = 0;
    if (startHost >= servers.size()) startHost = 0;
    for (size_t count = 0, index = startHost; count < servers.size(); ++count) {
        const auto& host = servers[index];
        if (++index == servers.size()) index = 0;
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
