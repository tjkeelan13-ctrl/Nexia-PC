// On-device observations for a player-reported Half-Life campaign stall.
// Only fixed categories survive a file-open call. Paths and file contents do not.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

namespace ghsequence {
enum class Map : unsigned { Unseen, Other, C0a0, C0a0a, C0a0b, C0a0c, C0a0d, C0a0e, C1a0 };
enum class Graph : unsigned { Unseen, Missing, Opened };
// Launch-lifetime observations. A single search can miss, then succeed in
// another directory. A write-open is not proof the game finished a rebuild.
enum Detail : unsigned {
    SkillRead = 1, SkillMissing = 2, SkillReadFailed = 4, GuardRead = 8,
    ArrivalCache = 16, ArrivalWrite = 32, ArrivalWriteFailed = 64, SaveRead = 128,
    HealthConfigured = 256, HealthUnconfirmed = 512, ArrivalRead = 1024, ChapterRead = 2048,
    HumanRoutes = 4096, RouteFailure = 8192, RestoredRoutes = 16384, ArrivalPacing = 32768
};
enum class Present { Unseen, Recent, Older };
enum class SendState { Ready, Sending, Received, Failed };
inline constexpr std::array<std::string_view,9> mapNames = {
    "unseen","other","c0a0","c0a0a","c0a0b","c0a0c","c0a0d","c0a0e","c1a0"
};
inline bool Equal(std::wstring_view name, std::string_view ascii) noexcept
{
    if (name.size() != ascii.size()) return false;
    for (size_t i = 0; i < name.size(); ++i) {
        const auto c = name[i];
        if ((c >= L'A' && c <= L'Z' ? c + (L'a'-L'A') : c) != ascii[i]) return false;
    }
    return true;
}
inline std::wstring_view Pop(std::wstring_view& path) noexcept
{
    const auto slash = path.find_last_of(L"\\/");
    const auto part = path.substr(slash == path.npos ? 0 : slash + 1);
    path = slash == path.npos ? std::wstring_view{} : path.substr(0, slash);
    return part;
}
struct Evidence { Map map = Map::Unseen; Graph graph = Graph::Unseen; };
class Observer {
    std::atomic<unsigned> bits{};
    static constexpr unsigned Active = 1u << 8;
public:
    void Begin(bool enabled) noexcept { bits.store(enabled ? Active : 0); }
    bool Enabled() const noexcept { return (bits.load(std::memory_order_relaxed) & Active) != 0; }
    unsigned Details() const noexcept { return bits.load(std::memory_order_relaxed) >> 16; }
    void Note(unsigned value) noexcept {
        auto previous = bits.load(std::memory_order_relaxed);
        while (previous & Active) {
            const auto next = previous | ((value & 0xffffu) << 16);
            if (next == previous || bits.compare_exchange_weak(previous,next,std::memory_order_relaxed)) return;
        }
    }
    void Write(std::wstring_view path, bool success) noexcept {
        if (Equal(Pop(path),"c0a0e.nod") && Equal(Pop(path),"graphs") && Equal(Pop(path),"maps"))
            Note(success ? ArrivalWrite : ArrivalWriteFailed);
    }
    Evidence Snapshot() const noexcept {
        const auto n = bits.load(std::memory_order_relaxed);
        return {Map(n & 15), Graph((n >> 4) & 3)};
    }
    void Open(std::wstring_view path, bool success, bool missing) noexcept {
        auto previous = bits.load(std::memory_order_relaxed);
        if (!(previous & Active)) return;
        auto leaf = Pop(path);
        const auto dot = leaf.rfind(L'.');
        if (dot == leaf.npos) return;
        if (Equal(leaf,"skill.cfg") && (path.empty() || Equal(Pop(path),"valve")))
            return Note(success ? SkillRead : (missing ? SkillMissing : SkillReadFailed));
        if (success && Equal(leaf,"barney.mdl") && Equal(Pop(path),"models")) return Note(GuardRead);
        if (success && Equal(leaf.substr(dot),".sav") && Equal(Pop(path),"save")) return Note(SaveRead);
        const bool graph = Equal(leaf.substr(dot),".nod");
        if (graph ? !Equal(Pop(path),"graphs") : !Equal(leaf.substr(dot),".bsp")) return;
        if (!Equal(Pop(path),"maps")) return;
        Map map = Map::Other;
        for (size_t i = 2; i < mapNames.size(); ++i)
            if (Equal(leaf.substr(0,dot),mapNames[i])) { map = Map(i); break; }
        while (previous & Active) {
            unsigned next;
            if (graph) {
                if (map == Map::Other || (previous & 15) != unsigned(map) || (!success && !missing)) return;
                // One search path can miss before another opens the same graph.
                if (((previous >> 4) & 3) == unsigned(Graph::Opened)) return;
                next = Active | unsigned(map) | (unsigned(success ? Graph::Opened : Graph::Missing) << 4);
            } else {
                if (!success || (previous & 15) == unsigned(map)) return;
                next = Active | unsigned(map);
                if (map == Map::C0a0e) next |= ArrivalRead << 16;
                if (map == Map::C1a0) next |= ChapterRead << 16;
            }
            next |= previous & 0xffff0000u;
            if (bits.compare_exchange_weak(previous,next,std::memory_order_relaxed)) return;
        }
    }
};
inline Present Presentation(uint64_t launch, uint64_t last, uint64_t now) noexcept {
    if (!launch || last <= launch || last > now) return Present::Unseen;
    return now-last <= 2000 ? Present::Recent : Present::Older;
}
inline std::string Payload(std::string version, Evidence e, Present p) {
    constexpr std::string_view graphs[] = {"unseen","missing","opened"};
    constexpr std::string_view frames[] = {"unseen","recent","older"};
    return "{\"schema\":\"nexia.half-life-sequence/1\",\"packageVersion\":\"" + version +
        "\",\"mapRead\":\"" + std::string(mapNames[unsigned(e.map)]) +
        "\",\"graphRead\":\"" + std::string(graphs[unsigned(e.graph)]) +
        "\",\"presentation\":\"" + std::string(frames[unsigned(p)]) + "\"}";
}
}
