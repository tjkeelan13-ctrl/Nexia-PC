// Experimental spill block preparation. The pager owns IO, synchronization,
// integrity checking and publication of restored pages.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#include "gh_lz4.h"

namespace ghspill {

enum class Encoding : uint8_t { Raw, Lz4 };

struct Block {
    Encoding encoding;
    size_t payloadBytes;
    std::span<const uint8_t> transfer;
};

inline constexpr size_t kDefaultAlignment = 4096;
inline constexpr size_t kDefaultSavings = 8192;

// Buffers may not overlap. Buffer addresses must also meet the requirements
// of the caller's IO mode. Raw fallback is a view of the original granule.
inline Block PrepareBlock(std::span<const uint8_t> source, std::span<uint8_t> scratch,
                          ghlz4::EncodeWorkspace& workspace,
                          size_t alignment = kDefaultAlignment, size_t minSavings = kDefaultSavings)
{
    const Block raw{Encoding::Raw, source.size(), source};
    if (!alignment || source.size() % alignment || source.size() > ghlz4::kMaxBlock) return raw;
    if (!minSavings) minSavings = 1;
    if (source.size() <= minSavings) return raw;

    const size_t limit = source.size() - minSavings;
    const size_t capacity = scratch.size() < limit ? scratch.size() : limit;
    const size_t alignedCapacity = capacity - capacity % alignment;
    if (!alignedCapacity) return raw;

    const size_t encoded = ghlz4::EncodeBlock(source, scratch.first(alignedCapacity), workspace);
    if (!encoded) return raw;
    const size_t padding = (alignment - encoded % alignment) % alignment;
    std::memset(scratch.data() + encoded, 0, padding);
    return {Encoding::Lz4, encoded, scratch.first(encoded + padding)};
}

// The staging buffer can be partially written on failure. Check the original
// granule's checksum before publishing even when this function succeeds.
inline bool RestoreBlock(Block block, std::span<uint8_t> staging, size_t alignment = kDefaultAlignment)
{
    if (staging.empty() || !block.payloadBytes || block.payloadBytes > block.transfer.size()) return false;
    if (block.encoding == Encoding::Raw) {
        if (block.payloadBytes != staging.size() || block.transfer.size() != staging.size()) return false;
        std::memcpy(staging.data(), block.transfer.data(), staging.size());
        return true;
    }
    if (block.encoding != Encoding::Lz4 || !alignment || staging.size() % alignment ||
        staging.size() > ghlz4::kMaxBlock || block.transfer.size() >= staging.size()) return false;
    const size_t padding = (alignment - block.payloadBytes % alignment) % alignment;
    if (block.transfer.size() - block.payloadBytes != padding) return false;
    return ghlz4::DecodeBlock(block.transfer.data(), block.payloadBytes, staging.data(), staging.size());
}

} // namespace ghspill
