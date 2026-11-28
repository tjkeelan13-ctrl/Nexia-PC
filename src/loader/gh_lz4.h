// Bounded LZ4 blocks for shader recipes and experimental spill records.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace ghlz4 {

inline bool DecodeBlock(const uint8_t* src, size_t sn, uint8_t* dst, size_t dn)
{
    size_t ip = 0, op = 0;
    while (ip < sn) {
        const uint8_t tok = src[ip++];
        size_t lit = tok >> 4;
        if (lit == 15) {
            uint8_t b;
            do {
                if (ip >= sn || lit > dn - op) return false;
                b = src[ip++];
                if (b > dn - op - lit) return false;
                lit += b;
            } while (b == 255);
        }
        if (lit > sn - ip || lit > dn - op) return false;
        if (lit) std::memcpy(dst + op, src + ip, lit);
        ip += lit;
        op += lit;
        if (ip == sn) break;
        if (sn - ip < 2) return false;
        const size_t off = src[ip] | (size_t(src[ip + 1]) << 8);
        ip += 2;
        if (!off || off > op) return false;
        size_t ml = (tok & 15) + 4;
        if ((tok & 15) == 15) {
            uint8_t b;
            do {
                if (ip >= sn || ml > dn - op) return false;
                b = src[ip++];
                if (b > dn - op - ml) return false;
                ml += b;
            } while (b == 255);
        }
        if (ml > dn - op) return false;
        for (size_t k = 0; k < ml; ++k, ++op) dst[op] = dst[op - off];
    }
    return op == dn;
}

inline constexpr size_t kMaxBlock = 64 * 1024;

struct EncodeWorkspace {
    std::array<uint16_t, 4096> positions;
};

namespace detail {

struct BlockWriter {
    std::span<uint8_t> output;
    size_t used = 0;

    bool Byte(uint8_t byte)
    {
        if (used == output.size()) return false;
        output[used++] = byte;
        return true;
    }

    bool Length(size_t extra)
    {
        while (extra >= 255) {
            if (!Byte(255)) return false;
            extra -= 255;
        }
        return Byte(static_cast<uint8_t>(extra));
    }

    bool Sequence(std::span<const uint8_t> literals, size_t offset = 0, size_t match = 0)
    {
        const size_t litCode = literals.size() < 15 ? literals.size() : 15;
        const size_t matchLength = offset ? match - 4 : 0;
        const size_t matchCode = matchLength < 15 ? matchLength : 15;
        if (!Byte(static_cast<uint8_t>((litCode << 4) | matchCode))) return false;
        if (litCode == 15 && !Length(literals.size() - 15)) return false;
        if (literals.size() > output.size() - used) return false;
        if (!literals.empty()) std::memcpy(output.data() + used, literals.data(), literals.size());
        used += literals.size();
        if (!offset) return true;
        return Byte(static_cast<uint8_t>(offset)) && Byte(static_cast<uint8_t>(offset >> 8)) &&
               (matchCode < 15 || Length(match - 19));
    }
};

inline uint32_t Load32(const uint8_t* p)
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

} // namespace detail

// The caller owns disjoint input, output and scratch buffers. Returns 0 if
// the block exceeds the supported size or does not fit the output budget.
inline size_t EncodeBlock(std::span<const uint8_t> src, std::span<uint8_t> out, EncodeWorkspace& ws)
{
    if (src.size() > kMaxBlock) return 0;
    detail::BlockWriter writer{out};
    ws.positions.fill(0);
    size_t anchor = 0, at = 0;
    // LZ4 leaves five final literal bytes and the last match starts at
    // least twelve bytes before the end of the uncompressed block.
    while (at + 12 <= src.size()) {
        const uint32_t word = detail::Load32(src.data() + at);
        uint16_t& position = ws.positions[(word * 2654435761u) >> 20];
        const uint16_t previous = position;
        position = static_cast<uint16_t>(at + 1);
        if (!previous || detail::Load32(src.data() + previous - 1) != word) {
            ++at;
            continue;
        }
        const size_t back = previous - 1;
        size_t match = 4;
        while (at + match < src.size() - 5 && src[at + match] == src[back + match])
            ++match;
        if (!writer.Sequence(src.subspan(anchor, at - anchor), at - back, match)) return 0;
        at += match;
        anchor = at;
    }
    if (!writer.Sequence(src.subspan(anchor))) return 0;
    return writer.used;
}

} // namespace ghlz4
