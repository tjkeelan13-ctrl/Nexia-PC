// Aggregate game depot transfer measurements. No request metadata leaves the downloader.
#pragma once
#include <atomic>
#include <cstdint>

namespace ghdl {

struct TransferSnapshot {
    uint64_t networkBytes;
    uint64_t installedBytes;
    uint64_t elapsedMs;
};

class TransferMetrics {
public:
    explicit TransferMetrics(uint64_t startedMs) noexcept : startedMs_(startedMs) {}

    void AddNetworkBytes(uint64_t bytes) noexcept
    {
        networkBytes_.fetch_add(bytes, std::memory_order_relaxed);
    }

    void AddInstalledBytes(uint64_t bytes) noexcept
    {
        installedBytes_.fetch_add(bytes, std::memory_order_relaxed);
    }

    TransferSnapshot Read(uint64_t nowMs) const noexcept
    {
        return {networkBytes_.load(std::memory_order_relaxed),
                installedBytes_.load(std::memory_order_relaxed),
                nowMs >= startedMs_ ? nowMs - startedMs_ : 0};
    }

private:
    const uint64_t startedMs_;
    std::atomic<uint64_t> networkBytes_{0};
    std::atomic<uint64_t> installedBytes_{0};
};

} // namespace ghdl
