// Aggregate game depot transfer measurements. No request metadata leaves the downloader.
#pragma once
#include <atomic>
#include <cstdint>

namespace ghdl {

struct TransferSnapshot {
    uint64_t networkBytes;
    uint64_t installedBytes;
    uint64_t elapsedMs;
    uint64_t diskReadBytes;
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

    // Logical payload bytes returned by file reads, including bytes reread by
    // a repair pass. OS cache hits are included.
    void AddDiskReadBytes(uint64_t bytes) noexcept
    {
        diskReadBytes_.fetch_add(bytes, std::memory_order_relaxed);
    }

    TransferSnapshot Read(uint64_t nowMs) const noexcept
    {
        return {networkBytes_.load(std::memory_order_relaxed),
                installedBytes_.load(std::memory_order_relaxed),
                nowMs >= startedMs_ ? nowMs - startedMs_ : 0,
                diskReadBytes_.load(std::memory_order_relaxed)};
    }

private:
    const uint64_t startedMs_;
    std::atomic<uint64_t> networkBytes_{0};
    std::atomic<uint64_t> installedBytes_{0};
    std::atomic<uint64_t> diskReadBytes_{0};
};

} // namespace ghdl
