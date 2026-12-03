// A single explicitly requested reproduction. Checkpoints describe observations
// made while a launch is alive; a missing close does not establish its outcome.
#pragma once
#include "gh_session_outcome.h"
#include <array>
#include <charconv>
#include <optional>

namespace ghcapture {
enum class Status { Off, Armed, Sending, Confirmed, Failed };
constexpr std::string_view armPrefix = "nexia.capture-next/1\n";
constexpr uint64_t armLifetime = 72 * 60 * 60;

inline uint64_t ArmTime(std::string_view record, uint64_t now)
{
    if (!record.starts_with(armPrefix) || record.back() != '\n') return 0;
    record.remove_prefix(armPrefix.size());
    if (record.size() < 2) return 0;
    record.remove_suffix(1);
    uint64_t when = 0;
    const auto end = record.data() + record.size();
    auto read = std::from_chars(record.data(), end, when);
    return read.ec == std::errc{} && read.ptr == end && when && now >= when && now - when < armLifetime ? when : 0;
}

using RunKey = std::array<uint8_t, 16>;
struct Stage {
    ghsession::Phase phase = ghsession::Phase::Starting;
    ghsession::Architecture arch = ghsession::Architecture::Unknown;
    bool close = false;
};

inline std::string ToJson(const RunKey& key, uint64_t version, ghsession::Title title, Stage stage)
{
    // A close is an erasure request. Even when a cancelled open never left
    // the console, the fixed close schema must reveal no game/build details.
    if (stage.close) {
        version = 0;
        title = ghsession::Title::Other;
        stage = {ghsession::Phase::Starting, ghsession::Architecture::Unknown, true};
    }
    constexpr char hex[] = "0123456789abcdef";
    std::string result = R"({"schema":"nexia.launch-checkpoint/1","run":")";
    for (const auto byte : key) {
        result.push_back(hex[byte >> 4]);
        result.push_back(hex[byte & 15]);
    }
    result += R"(","packageVersion":")" + ghsession::VersionString(version);
    result += R"(","title":")";
    result += ghsession::Name(title, ghsession::TitleNames);
    result += R"(","phase":")";
    result += ghsession::Name(stage.phase, ghsession::PhaseNames);
    result += R"(","architecture":")";
    result += ghsession::Name(stage.arch, ghsession::ArchitectureNames);
    result += stage.close ? R"(","event":"close"})" : R"(","event":"open"})";
    return result;
}

// One worker serializes requests for this run. If two phase transitions occur
// during a slow request, send only the latest. A close always wins.
class Outbox {
    Stage wanted{};
    uint64_t revision = 1, attempted = 0;
    bool acknowledged = false, inFlight = false;
public:
    bool Advance(ghsession::Phase phase, ghsession::Architecture arch)
    {
        if (wanted.close || (phase != ghsession::Phase::GuestExecution && phase != ghsession::Phase::FramePresented) ||
            phase <= wanted.phase) return false;
        wanted = {phase, arch, false};
        ++revision;
        return true;
    }
    void Close() { if (!wanted.close) { wanted.close = true; ++revision; } }
    bool CanRetry() const { return !wanted.close && !acknowledged && !inFlight; }
    bool Retry()
    {
        if (!CanRetry()) return false;
        // A worker allocation can fail before it tries the original revision.
        if (attempted == revision) ++revision;
        return true;
    }
    std::optional<Stage> Next()
    {
        if (revision == attempted) return {};
        attempted = revision;
        inFlight = true;
        return wanted;
    }
    void Complete(Stage sent, bool ok)
    {
        inFlight = false;
        if (!sent.close && ok) acknowledged = true;
    }
    bool HasAcknowledgement() const { return acknowledged; }
};
}
