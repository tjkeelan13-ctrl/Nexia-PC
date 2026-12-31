// Numeric gameplay observations. No strings from a guest, controller data,
// identifiers or free-form map names enter the report.
#pragma once
#include "gh_live_sequence.h"
#include "gh_session_outcome.h"
#include <algorithm>
#include <atomic>
#include <optional>
#include <string>

namespace ghgame {
enum class Kind { Sample, StartupWait, FrameGap, Recovery, Map, End };
enum class Stage : unsigned { Launch, Window, Context, Swap, Present };
enum class Pad { Unknown, Connected, Absent };
inline constexpr std::string_view kinds[] = {"sample","startup_wait","frame_gap","recovery","map","end"};
inline constexpr std::string_view stages[] = {"launch","window","context","swap","present"};
inline constexpr std::string_view pads[] = {"unknown","connected","absent"};
inline constexpr std::string_view graphs[] = {"unseen","missing","opened"};
inline constexpr std::string_view presentations[] = {"unseen","recent","older"};
inline constexpr uint64_t limitMs = 259200000;

struct Observation {
    uint64_t frames{}, last{}, longest{};
    Stage stage{};
    Pad pad{};
    ghsequence::Evidence evidence{};
    unsigned details{};
};

// The render thread only updates atomics. Repeats from Nexia's keepalive,
// failed swaps and occlusion checks do not count as progress.
struct Signals {
    std::atomic<unsigned> paused{}, glMode{}, glInput{};
    std::atomic<bool> enabled{};
    std::atomic<uint64_t> frames{}, last{}, longest{};
    std::atomic<Stage> stage{};
    void Begin() noexcept {
        frames = last = longest = 0;
        glMode = glInput = 0;
        stage = Stage::Launch;
        enabled = true;
    }
    unsigned GlDetails() const noexcept {
        return (glMode.load(std::memory_order_relaxed) & 0xcffcu) |
               (glInput.load(std::memory_order_relaxed) & 0x3003u);
    }
    void Advance(Stage s) noexcept {
        auto old = stage.load(std::memory_order_relaxed);
        while (old < s && !stage.compare_exchange_weak(old, s, std::memory_order_relaxed)) {}
    }
    void Present(uint64_t now) noexcept {
        if (!enabled.load(std::memory_order_relaxed)) return;
        const auto prior = last.exchange(now);
        if (prior && now > prior) {
            auto high = longest.load(std::memory_order_relaxed);
            while (high < now-prior && !longest.compare_exchange_weak(high, now-prior)) {}
        }
        Advance(Stage::Present);
        ++frames;
    }
    Observation Read() noexcept {
        return {frames.load(), last.load(), longest.exchange(0), stage.load(), Pad::Unknown, {}};
    }
    void Pause(unsigned bit, bool on) noexcept {
        if (on) paused.fetch_or(bit);
        else paused.fetch_and(~bit);
    }
};

// Preserve the previous browser-only format until a multiplayer action.
inline unsigned GmodDetails(unsigned menu,unsigned network) {
    if (!(network & 0x1fffu)) return (menu & 0x7fffu) | ((menu & 0x8000u) ? 4096u : 0u);
    return 0x8000u | (network & 0x1fffu) | ((menu & 512u) ? 0x2000u : 0u) |
           ((menu & (4096u|8192u|32768u)) ? 0x4000u : 0u);
}

struct Report {
    uint64_t version{};
    ghsession::Title title{};
    Kind reason{};
    uint64_t elapsedSec{}, spanMs{}, frames{}, maxGapMs{}, gapMs{};
    ghsequence::Evidence evidence{};
    ghsequence::Present presentation{};
    Pad pad{};
    Stage stage{};
    unsigned details{};

    std::string Json() const {
        std::string s = R"({"schema":"nexia.gameplay/1")";
        auto field = [&](const char* k, std::string_view v){
            s += ",\""; s += k; s += "\":\""; s += v; s += '"';
        };
        field("packageVersion", ghsession::VersionString(version));
        field("title", ghsession::Name(title, ghsession::TitleNames));
        field("reason", kinds[unsigned(reason)]);
        s += ",\"elapsedSec\":" + std::to_string(elapsedSec) + ",\"spanMs\":" + std::to_string(spanMs) +
             ",\"frames\":" + std::to_string(frames) + ",\"maxGapMs\":" + std::to_string(maxGapMs) +
             ",\"gapMs\":" + std::to_string(gapMs);
        field("mapRead", ghsequence::mapNames[unsigned(evidence.map)]);
        field("graphRead", graphs[unsigned(evidence.graph)]);
        field("presentation", presentations[unsigned(presentation)]);
        field("pad", pads[unsigned(pad)]);
        field("stage", stages[unsigned(stage)]);
        if (details) s += ",\"details\":" + std::to_string(details);
        return s + "}";
    }
};

// Poll every 500 ms on a separate thread. A gap is evidence, not a claim
// about a hang. Measure the interval between reports in active time only.
class Sampler {
    ghsession::Title title;
    uint64_t version, start, previous, baseline, window, nextSample;
    uint64_t baseCount{}, lastCount{}, high{}, lastAlert{}, changedAt{}, lastMap{};
    unsigned gapStep{}, earlyAlerts{}, startupStep{};
    bool alerted{}, reset{}, mapPending{};
    unsigned previousDetails{}, networkSent{};
    uint64_t networkChangedAt{};
    ghsequence::Evidence observed{};
public:
    Sampler(ghsession::Title game, uint64_t build, uint64_t now)
        : title(game), version(build), start(now), previous(now), baseline(now),
          window(now), nextSample(now + (game==ghsession::Title::GarrysMod ||
              game==ghsession::Title::GeometryDash ? 10000 : 30000)) {}

    std::optional<Report> Tick(uint64_t now, Observation o, bool paused, bool end=false) {
        using namespace ghsequence;
        if (now < start || now-start >= limitMs) return {};
        if (paused || reset || now < previous || now-previous >= 2000 || o.frames < lastCount) {
            baseline = window = previous = now;
            if (networkChangedAt) networkChangedAt=now;
            nextSample = now+30000;
            lastCount = baseCount = o.frames;
            gapStep = startupStep = 0;
            high = 0;
            alerted = false;
            reset = paused;
            if (mapPending) changedAt = now;
            return {};
        }
        previous = now;
        const bool advanced = o.frames > lastCount;
        lastCount = o.frames;
        const auto age = now - std::clamp(o.last, baseline, now);
        const auto gap = o.frames ? age : 0;
        // The first frame after resume can include time spent suspended.
        if (o.longest <= now-baseline) high = (std::max)(high,o.longest);
        high = (std::max)(high,gap);
        if (title != ghsession::Title::HalfLife) o.evidence = {};
        if (observed.map != o.evidence.map || observed.graph != o.evidence.graph) {
            observed = o.evidence;
            changedAt = now;
            mapPending = observed.map >= Map::C0a0;
        }
        std::optional<Kind> why;
        if (advanced) {
            if (alerted) why = Kind::Recovery;
            gapStep = 0;
            alerted = false;
        }
        if (end) {
            if (!o.frames && !observedMap() && o.stage == Stage::Launch && now-start < 1000) return {};
            why = Kind::End;
        } else if (!o.frames) {
            constexpr uint64_t steps[] = {10000,30000,90000};
            if (startupStep < 3 && now-baseline >= steps[startupStep]) {
                ++startupStep;
                why = Kind::StartupWait;
            }
        } else if (!advanced) {
            constexpr uint64_t steps[] = {3000,10000,30000,90000};
            if (gapStep < 4 && gap >= steps[gapStep]) {
                if (gapStep || earlyAlerts < 3 || now-lastAlert >= 60000) {
                    if (!gapStep) { ++earlyAlerts; lastAlert = now; }
                    why = Kind::FrameGap;
                    alerted = true;
                }
                ++gapStep;
            }
        }
        // Allow graph lookups to settle. Do not require rendering to stop:
        // the tram can be stuck with healthy frame delivery and camera input.
        if (!why && mapPending && now-changedAt >= 5000 && (!lastMap || now-lastMap >= 10000)) {
            why = Kind::Map;
            lastMap = now;
            mapPending = false;
        }
        // A quick server-list attempt may be over before the next minute.
        // Coalesce the burst of callbacks and cap additional receipts.
        if (title==ghsession::Title::GarrysMod && (o.details & 0x8000u) && networkSent<4) {
            if (o.details!=previousDetails) {
                previousDetails=o.details;
                if (!networkChangedAt) networkChangedAt=now;
            }
            if (networkChangedAt && now-networkChangedAt>=2500) {
                if (!why) why=Kind::Sample;
                networkChangedAt=0;
                ++networkSent;
            }
        }
        if (now >= nextSample) {
            if (!why) why = Kind::Sample;
            nextSample = now + ((title==ghsession::Title::GeometryDash && now-start<20000) ? 15000 : 60000);
        }
        if (!why) return {};
        Report r{version,title,*why,(now-start)/1000,now-window,
                 std::min<uint64_t>(o.frames-baseCount,2147483647),high,gap,observed,
                 Presentation(start,o.last,now),o.pad,o.stage};
        if (title != ghsession::Title::Other) r.details = o.details & 0xffffu;
        baseCount = o.frames;
        window = now;
        high = 0;
        return r;
    }
private:
    bool observedMap() const { return observed.map >= ghsequence::Map::C0a0; }
};
}
