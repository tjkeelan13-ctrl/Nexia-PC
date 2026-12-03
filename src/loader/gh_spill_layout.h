#pragma once

#include <cstddef>
#include <cstdint>

namespace ghspill {
// A partial final granule transfers fewer bytes within its original slot.
// Codec workers also keep the stride of their upfront allocation.
struct SlotLayout {
    std::uint64_t granule;
    constexpr std::uint64_t FileOffset(std::uint32_t slot) const { return slot * granule; }
    constexpr std::size_t CodecOffset(unsigned worker) const
    {
        return worker * (static_cast<std::size_t>(granule) + 4096);
    }
};
}
