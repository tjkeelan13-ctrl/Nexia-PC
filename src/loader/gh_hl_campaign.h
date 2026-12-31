// Narrow Half-Life campaign compatibility helpers. The map and configuration
// are read-only inputs. Use only navigation data created by GoldSrc.
#pragma once
#include "gh_live_sequence.h"
#include "gh_zip.h"
#include <algorithm>
#include <array>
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

inline std::optional<bool> ArrivalMap(std::wstring_view path) noexcept {
    const auto leaf=ghsequence::Pop(path);
    if (leaf.size()<5 || !ghsequence::Equal(leaf.substr(leaf.size()-4),".bsp") ||
        !ghsequence::Equal(ghsequence::Pop(path),"maps")) return {};
    return ghsequence::Equal(leaf,"c0a0e.bsp");
}

// This is an explicit fresh chapter launch, never a prediction that the
// guard failed. Keep the player's choice tied to the current map and app.
inline bool OfferChapter(unsigned app, bool stock, bool arrived, ghsequence::Map map,
                         bool transferring) noexcept {
    return app == 70 && stock && arrived && map == ghsequence::Map::C0a0e && !transferring;
}
enum class ChapterChoice { Stay, Ask, Cancel, Restart };
inline ChapterChoice ChapterButton(bool confirming, bool offered, bool x, bool a, bool b) noexcept {
    if (b || !offered) return confirming ? ChapterChoice::Cancel : ChapterChoice::Stay;
    if (confirming) return a && !x ? ChapterChoice::Restart : ChapterChoice::Stay;
    return x && !a ? ChapterChoice::Ask : ChapterChoice::Stay;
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

// GoldSrc's x86 graph version 16, as described in Valve's public
// dlls/nodes.h and CGraph::FSaveGraph in dlls/nodes.cpp. Inspect data only.
// Never dereference the saved pointers. Limit the walk to small intro graphs.
struct Routes {
    static constexpr unsigned maxNodes = 64;
    unsigned land{}, reachable{};
    bool recognized{};
    std::array<std::array<uint32_t,3>,maxNodes> origins{};
    bool usable() const noexcept { return recognized && reachable; }
    bool complete() const noexcept { return usable() && reachable == land*(land-1); }
    bool prefer(const Routes& other) const noexcept {
        // Require the same waypoints for an intact graph, and never trade
        // one disconnected component for another.
        return recognized && other.complete() && other.reachable > reachable &&
               (!land || (other.land == land && other.origins == origins));
    }
};

inline Routes CheckRoutes(std::span<const uint8_t> file) noexcept {
    constexpr unsigned header = 4+8396, nodeBytes = 88, linkBytes = 24, sortBytes = 16;
    constexpr unsigned maxNodes = Routes::maxNodes;
    constexpr Routes invalid{0,0,true};
    if (file.size()<4) return invalid;
    auto read = [file](size_t p){ return ghzip::Rd32(file.data()+p); };
    if (read(0)!=16) return {};
    if (file.size()<header) return invalid;
    const unsigned nodes=read(4+24), links=read(4+28), bytes=read(4+32), hashes=read(4+8384);
    if (nodes>maxNodes || links>maxNodes*maxNodes) return {};
    if (nodes<2 || !links || !bytes || !hashes || !read(4) || !read(8) || !read(12)) return invalid;
    const unsigned linkStart=header+nodeBytes*nodes;
    const unsigned routeStart=linkStart+linkBytes*links+sortBytes*nodes;
    const uint64_t expected=routeStart+uint64_t(bytes)+2ull*hashes;
    if (expected!=file.size()) return expected>file.size() ? invalid : Routes{};

    // Read the precomputed next-hop table used by a human who can operate
    // doors. A physically present link need not be walkable by this hull.
    uint8_t next[maxNodes][maxNodes]{};
    uint64_t adjacent[maxNodes]{};
    bool land[maxNodes]{};
    Routes result{0,0,true};
    for (unsigned from=0;from<nodes;++from) {
        const unsigned node=header+from*nodeBytes;
        land[from]=(read(node+28)&1)!=0;
        if (land[from]) result.origins[result.land++]={read(node),read(node+4),read(node+8)};
        const unsigned first=read(node+36), count=read(node+32);
        if (first>links || count>links-first) return invalid;
        for (unsigned j=first;j<first+count;++j) {
            const unsigned link=linkStart+j*linkBytes, dest=read(link+4);
            if (read(link)!=from || dest>=nodes) return invalid;
            if ((read(link+16)&(2|16))==2) adjacent[from] |= 1ull<<dest;
        }
        unsigned p=read(node+52);
        for (unsigned dest=0;dest<nodes;) {
            if (p>=bytes) return invalid;
            const int op=int8_t(file[routeStart+p++]);
            const unsigned run=op<0 ? unsigned(-op) : unsigned(op+1);
            if (run>nodes-dest || (op>=0 && p>=bytes)) return invalid;
            int target=int(from);
            if (op>=0) {
                target+=int8_t(file[routeStart+p++]);
                if (target<0) target+=int(nodes);
                else if (target>=int(nodes)) target-=int(nodes);
                if (target<0 || target>=int(nodes)) return invalid;
            }
            // A negative run encodes consecutive direct destinations.
            for (unsigned j=0;j<run;++j,++dest)
                next[from][dest]=uint8_t(op<0 ? dest : unsigned(target));
        }
    }
    for (unsigned src=0;src<nodes;++src) for (unsigned dst=0;dst<nodes;++dst) {
        if (src==dst || !land[src] || !land[dst]) continue;
        unsigned at=src;
        for (unsigned step=0;step<nodes && at!=dst;++step) {
            const auto to=next[at][dst];
            if (at==to || !(adjacent[at] & (1ull<<to))) break;
            at=to;
        }
        if (at==dst) ++result.reachable;
    }
    std::sort(result.origins.begin(),result.origins.begin()+result.land);
    return result;
}

// Use the real elapsed time. GoldSrc advances movement and scripted turns
// against its own clock. Avoid bursts of tiny intervals at the last stop,
// and do not repay the time spent loading or pausing with a burst of frames.
struct ArrivalClock {
    int64_t due{};
    int64_t DelayUs(int64_t now, bool active) noexcept {
        constexpr int64_t interval = 16667;
        if (!active) { due=0; return 0; }
        if (!due || now>=due || due-now>interval) {
            due=now+interval;
            return 0;
        }
        const auto pause=due-now;
        due+=interval;
        return pause;
    }
};
}
