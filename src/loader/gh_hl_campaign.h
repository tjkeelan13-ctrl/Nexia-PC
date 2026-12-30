// Narrow Half-Life campaign compatibility helpers. The map and configuration
// are read-only inputs. Only GoldSrc creates or updates navigation data.
#pragma once
#include "gh_live_sequence.h"
#include "gh_zip.h"
#include <charconv>
#include <cmath>
#include <optional>
#include <span>

namespace ghtram {
// Keep the shipped graph intact. Route only the stock game's arrival graph
// (not a mod, save, or the rest of the navigation directory) after VFS resolution.
inline bool ArrivalGraph(std::wstring_view relative) noexcept {
    return ghsequence::Equal(relative, R"(valve\maps\graphs\c0a0e.nod)");
}

// A BSP without node entities needs its existing graph. Fail open to that
// graph for any unfamiliar layout. Re-key generated data after a map update.
inline std::optional<uint32_t> RebuildKey(std::span<const uint8_t> bsp) noexcept {
    constexpr unsigned headerBytes = 4 + 15 * 8; // GoldSrc v30, lump 0 is entity text
    if (bsp.size() < headerBytes || ghzip::Rd32(bsp.data()) != 30) return {};
    const auto offset = ghzip::Rd32(bsp.data() + 4);
    const auto size = ghzip::Rd32(bsp.data() + 8);
    if (offset < headerBytes || offset > bsp.size() || size > bsp.size() - offset || !size) return {};
    std::string_view entities(reinterpret_cast<const char*>(bsp.data() + offset),size);
    constexpr std::string_view key = R"("classname")";
    unsigned nodes = 0;
    while (!entities.empty()) {
        const auto at = entities.find(key);
        if (at == entities.npos) break;
        entities.remove_prefix(at + key.size());
        const auto value = entities.find_first_not_of(" \n\r\t");
        if (value == entities.npos) break;
        if (entities.substr(value).starts_with(R"("info_node")") && ++nodes == 2)
            return ghzip::Crc32(bsp.data(), bsp.size());
    }
    return {};
}

// Check for the three positive guard health defaults. Custom scripts can
// supply them indirectly: an inconclusive check is diagnostic only.
inline bool HasGuardDefaults(std::string_view cfg) noexcept {
    constexpr std::string_view prefix = "sk_barney_health";
    unsigned seen = 0;
    while (!cfg.empty()) {
        const auto end = cfg.find_first_of("\r\n");
        auto line = cfg.substr(0,end);
        cfg.remove_prefix(end == cfg.npos ? cfg.size() : end + 1);
        line = line.substr(0,line.find("//"));
        auto token = [&line]() {
            const auto start = line.find_first_not_of(" \t\"");
            if (start == line.npos) return std::string_view{};
            line.remove_prefix(start);
            const auto word = line.substr(0,line.find_first_of(" \t\""));
            line.remove_prefix(word.size());
            return word;
        };
        const auto key = token();
        if (key.size() != prefix.size()+1 || !key.starts_with(prefix) || key.back() < '1' || key.back() > '3') continue;
        const auto value = token();
        const unsigned bit = 1u << (key.back()-'1');
        seen &= ~bit;
        if (value.empty()) continue;
        float hp = 0;
        const auto endValue = value.data()+value.size();
        const auto parsed = std::from_chars(value.data(),endValue,hp);
        if (parsed.ec == std::errc{} && parsed.ptr == endValue && std::isfinite(hp) && hp > 0) seen |= bit;
    }
    return seen == 7;
}
}
