// Explicit synthetic working-set experiment. No guest pointer enters this API.
#pragma once
#include "gh_spill_codec.h"
#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

namespace ghmemexp {
inline constexpr size_t PageBytes = ghlz4::kMaxBlock;
inline constexpr size_t PagesPerWindow = 64;
inline constexpr size_t WindowBytes = PagesPerWindow * PageBytes;
inline constexpr uint64_t MiB = 1ull << 20;
inline constexpr uint64_t QuickBytes = 128 * MiB;
inline constexpr uint64_t FullBytes = 6144 * MiB;
inline constexpr uint64_t StorageReserve = 256 * MiB;

// The file uses packed offsets. Addressing the arena and totals always uses
// 64 bits, even though the temporary file has a much smaller, explicit cap.
inline uint64_t BackingLimit(uint64_t bytes) { return bytes <= QuickBytes ? 16 * MiB : 512 * MiB; }
enum class State { Writing, Reading, Verified, Cancelled, Storage, Space, Memory, Read, Write, Integrity, Invalid };
struct Result {
    State state = State::Writing;
    uint64_t target = 0, evicted = 0, verified = 0, written = 0, read = 0;
    uint64_t peakCommitted = 0, bookkeeping = 0, lz4Pages = 0, rawPages = 0;
    uint64_t appBefore = 0, appHigh = 0, appLimit = 0;
    uint64_t writeMs = 0, readMs = 0, worstReadWindowUs = 0;
};
struct Record { uint64_t fileOffset; uint32_t payload, transfer; ghspill::Encoding encoding; };

// Each 64-page window contains one deterministic noise page (raw fallback).
// Repeated pages contain a page-specific pattern so swaps/aliases are detected.
inline void FillFixture(std::span<uint8_t> page, size_t number)
{
    uint32_t seed = static_cast<uint32_t>(number + 1) * 0x9e3779b9u;
    const size_t prefix = number % PagesPerWindow == 0 ? PageBytes : 256;
    for (size_t i = 0; i < prefix; i += sizeof(seed)) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        std::memcpy(page.data() + i, &seed, sizeof(seed));
    }
    for (size_t n = prefix; n < page.size(); n *= 2)
        std::memcpy(page.data() + n, page.data(), n);
}

// io owns the OS reservation and the delete-on-close file. The gate runs
// between windows to poll cancel, sample quota and present aggregate progress.
template<class Storage, class Gate>
Result Run(uint64_t target, Storage& io, Gate gate)
{
    using Clock = std::chrono::steady_clock;
    Result r;
    r.target = target;
    if (target == 0 || target > FullBytes || target % WindowBytes || sizeof(size_t) < 8) {
        r.state = State::Invalid;
        return r;
    }
    const size_t windows = static_cast<size_t>(target / WindowBytes);
    std::vector<Record> records(static_cast<size_t>(target / PageBytes));
    std::vector<uint8_t> scratch(PageBytes), expected(PageBytes);
    ghlz4::EncodeWorkspace codec{};
    r.bookkeeping = records.size() * sizeof(Record) + scratch.size() + expected.size() + sizeof(codec);
    auto fail = [&](State error) { r.state = error; return r; };
    for (bool restore : {false, true}) {
        r.state = restore ? State::Reading : State::Writing;
        const auto start = Clock::now();
        for (size_t i = 0; i < windows; ++i) {
            const auto permission = gate(r, false);
            if (permission != r.state) return fail(permission);
            // Alternate the top and bottom of the reservation so the first
            // restored window of a full experiment is already above 5 GiB.
            const size_t window = !restore ? i : (i % 2 == 0 ? windows - 1 - i/2 : i/2);
            const uint64_t offset = uint64_t(window) * WindowBytes;
            const auto windowStart = Clock::now();
            uint8_t* committed = io.Commit(offset, WindowBytes);
            if (!committed) return fail(State::Memory);
            r.peakCommitted = WindowBytes;
            for (size_t j = 0; j < PagesPerWindow; ++j) {
                const size_t number = window * PagesPerWindow + j;
                const auto page = std::span<uint8_t>(committed + j * PageBytes, PageBytes);
                Record& rec = records[number];
                if (restore) {
                    auto data = std::span(scratch).first(rec.transfer);
                    if (!io.Read(rec.fileOffset, data)) return fail(State::Read);
                    r.read += rec.transfer;
                    if (!ghspill::RestoreBlock({rec.encoding, rec.payload, data}, page)) return fail(State::Integrity);
                    FillFixture(expected, number);
                    if (std::memcmp(page.data(), expected.data(), PageBytes)) return fail(State::Integrity);
                    r.verified += PageBytes;
                } else {
                    FillFixture(page, number);
                    const auto block = ghspill::PrepareBlock(page, scratch, codec);
                    if (block.transfer.size() > BackingLimit(target) - r.written) return fail(State::Space);
                    if (!io.Write(r.written, block.transfer)) return fail(State::Write);
                    rec = {r.written, static_cast<uint32_t>(block.payloadBytes),
                           static_cast<uint32_t>(block.transfer.size()), block.encoding};
                    r.written += rec.transfer;
                    if (block.encoding == ghspill::Encoding::Lz4) ++r.lz4Pages;
                    else ++r.rawPages;
                }
            }
            const auto healthy = gate(r, true);
            if (healthy != r.state) return fail(healthy);
            if (!io.Decommit(offset, WindowBytes)) return fail(State::Memory);
            if (!restore) r.evicted += WindowBytes;
            else {
                const auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - windowStart).count();
                r.worstReadWindowUs = (std::max)(r.worstReadWindowUs, static_cast<uint64_t>(us));
            }
        }
        if (!restore && !io.Flush()) return fail(State::Write);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
        (restore ? r.readMs : r.writeMs) = static_cast<uint64_t>(ms);
    }
    r.state = State::Verified;
    return r;
}

inline const char* Name(State state)
{
    switch (state) {
        case State::Writing: return "writing";
        case State::Reading: return "restoring";
        case State::Verified: return "verified";
        case State::Cancelled: return "cancelled";
        case State::Storage: return "storage_unavailable";
        case State::Space: return "storage_headroom";
        case State::Memory: return "memory_unavailable";
        case State::Read: return "short_read";
        case State::Write: return "write_failed";
        case State::Integrity: return "integrity_failure";
        default: return "invalid_size";
    }
}
inline std::string Json(const Result& r)
{
    std::string s = "{\"schema\":\"nexia.memory-experiment/1\",\"status\":\"";
    s += Name(r.state);
    s += '"';
    auto field = [&](const char* key, uint64_t value) {
        s += ",\""; s += key; s += "\":"; s += std::to_string(value);
    };
    field("logicalTargetBytes", r.target); field("evictedBytes", r.evicted); field("verifiedBytes", r.verified);
    field("storageWrittenBytes", r.written); field("storageReadBytes", r.read);
    field("peakArenaCommitBytes", r.peakCommitted); field("bookkeepingBytes", r.bookkeeping);
    field("lz4Pages", r.lz4Pages); field("rawPages", r.rawPages);
    field("appUsageBeforeBytes", r.appBefore); field("sampledPeakAppUsageBytes", r.appHigh); field("appLimitBytes", r.appLimit);
    field("evictionMs", r.writeMs); field("restoreMs", r.readMs); field("slowestVerifiedWindowUs", r.worstReadWindowUs);
    return s + "}\n";
}
} // namespace ghmemexp
