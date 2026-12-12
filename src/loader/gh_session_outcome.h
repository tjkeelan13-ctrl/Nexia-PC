// Structured session evidence. Strings from guest logs never enter this record.
#pragma once

#include "gh_zip.h"
#include "gh_crash_trace.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace ghsession {

enum class Outcome : uint8_t {
    InProgress, Interrupted, UserQuit, CleanExit, ErrorExit, LaunchFailed, RuntimeFailed, Crash, Unknown
};
inline constexpr bool NormalReturn(Outcome outcome) noexcept
{
    return outcome == Outcome::CleanExit || outcome == Outcome::UserQuit;
}

// A Guide quit normally completes on the guest's next shared Present.
// Some guests render elsewhere. Only an explicit confirmation arms this clock.
class GuideQuitDeadline {
    uint64_t first = 0;
    bool armed = false;
public:
    static constexpr uint64_t GraceMs = 1500;
    bool Ready(bool confirmed, uint64_t now, bool failurePublished, bool transferring) {
        if (!confirmed) { armed = false; return false; }
        if (!armed) { first = now; armed = true; }
        return !failurePublished && !transferring && now - first >= GraceMs;
    }
};

enum class Phase : uint8_t { Starting, ResolvingExecutable, ReadingExecutable, MappingImage, GuestExecution, FramePresented };
enum class Architecture : uint8_t { Unknown, X86Interpreter, X86Native, X64 };
// Values are stored in the local checkpoint. Append newly supported titles.
enum class Title : uint8_t { Other, HalfLife, GeometryDash, GarrysMod };
enum class Reason : uint8_t {
    None, TitleInitialization, UnreadableExecutable, InvalidExecutable, UnsupportedImage,
    ImageAllocation, ImageMapping, RuntimeFailure, GuestException, MissingExitEvidence,
    NativeMissingImport, NativeCallFrame, NativePointerWidth, NativeThreadSetup, NativeWait, NativeUnreported,
    AccessRead, AccessWrite, AccessExecute, MainImageAccessRead, MainImageAccessWrite, MainImageAccessExecute,
    ReadGraphicsLibrary, ReadAudioLibrary, ReadGameEngine, ReadSteamLibrary, ReadLauncher, ReadSystemLibrary,
    ReadAfterGlProbe, NativeMissingCrt, NativeMissingSystem, NativeMissingGraphics, NativeMissingAudio,
    NativeMissingInput, NativeMissingNetwork, NativeMissingSteam,
    ReadLauncherStartup, ReadLauncherWindow, ReadLauncherInput, ReadLauncherGraphics,
    ReadLauncherFile, ReadLauncherModule, ReadLauncherApi,
    SteamSetupBridgeMissing, SteamSetupStorage, SteamSetupCacheContents, SteamSetupDownload,
    SteamSetupIntegrity, SteamSetupMemory, SteamSetupWorker, SteamSetupBridgeLoad,
    SteamLoginRuntime, SteamLoginLocalRecord, SteamLoginDisconnect, SteamLoginConnect,
    SteamLoginConfirmation, SteamLoginAccountMismatch, SteamLoginServices, SteamLoginUnfinished
};

inline constexpr bool IsSteamSetupFailure(Reason reason) noexcept
{
    return reason >= Reason::SteamSetupBridgeMissing && reason <= Reason::SteamLoginUnfinished;
}

inline constexpr bool IsMissingImport(Reason reason)
{
    return reason == Reason::NativeMissingImport ||
           (reason >= Reason::NativeMissingCrt && reason <= Reason::NativeMissingSteam);
}

inline constexpr auto OutcomeNames = std::to_array<std::string_view>({
    "in_progress", "interrupted", "user_quit", "clean_exit", "error_exit",
    "launch_failed", "runtime_failed", "crash", "unknown",
});
inline constexpr auto PhaseNames = std::to_array<std::string_view>({
    "starting", "resolving_executable", "reading_executable", "mapping_image",
    "guest_execution", "frame_presented",
});
inline constexpr auto ArchitectureNames = std::to_array<std::string_view>({
    "unknown", "x86_interpreter", "x86_native", "x64",
});
inline constexpr auto TitleNames = std::to_array<std::string_view>({
    "other", "half-life", "geometry-dash", "garrys-mod",
});
inline constexpr auto ReasonNames = std::to_array<std::string_view>({
    "none", "title_initialization", "unreadable_executable", "invalid_executable", "unsupported_image",
    "image_allocation", "image_mapping", "runtime_failure", "guest_exception", "missing_exit_evidence",
    "native_missing_import", "native_call_frame", "native_pointer_width", "native_thread_setup", "native_wait", "native_unreported",
    "access_read", "access_write", "access_execute", "main_image_access_read", "main_image_access_write", "main_image_access_execute",
    "read_graphics_library", "read_audio_library", "read_game_engine", "read_steam_library", "read_launcher", "read_system_library",
    "read_after_gl_probe", "native_missing_crt", "native_missing_system", "native_missing_graphics", "native_missing_audio",
    "native_missing_input", "native_missing_network", "native_missing_steam",
    "read_launcher_startup", "read_launcher_window", "read_launcher_input", "read_launcher_graphics",
    "read_launcher_file", "read_launcher_module", "read_launcher_api",
    "steam_setup_bridge_missing", "steam_setup_storage", "steam_setup_cache_contents", "steam_setup_download",
    "steam_setup_integrity", "steam_setup_memory", "steam_setup_worker", "steam_setup_bridge_load",
    "steam_login_runtime", "steam_login_local_record", "steam_login_disconnect", "steam_login_connect",
    "steam_login_confirmation", "steam_login_account_mismatch", "steam_login_services", "steam_login_unfinished",
});
static_assert(ReasonNames.size() == static_cast<size_t>(Reason::SteamLoginUnfinished) + 1);

template<class Enum, size_t N>
inline std::string_view Name(Enum value, const std::array<std::string_view, N>& names)
{
    const auto index = static_cast<size_t>(value);
    return index < N ? names[index] : "unknown";
}

inline Title KnownTitle(uint32_t appId)
{
    switch (appId) {
        case 70: return Title::HalfLife;
        case 322170: return Title::GeometryDash;
        case 4000: return Title::GarrysMod;
        default: return Title::Other;
    }
}

struct Result {
    uint64_t packageVersion = 0;
    uint64_t recordedAtSeconds = 0;  // private storage only
    Outcome outcome = Outcome::InProgress;
    Phase phase = Phase::Starting;
    Architecture architecture = Architecture::Unknown;
    Title title = Title::Other;
    Reason reason = Reason::None;
    uint32_t exitCode = 0, exceptionCode = 0;
    bool hasExitCode = false, missingApi = false, shareArmed = false;
    uint16_t launcherSite = 0;  // build-local ID for a confirmed x64 read fault in the launcher
    uint64_t traceGeneration = 0;  // in-memory only; restored outcomes must never borrow another run’s log
};

inline bool HasLauncherReadEvidence(const Result& result) noexcept
{
    return result.outcome == Outcome::Crash && result.architecture == Architecture::X64 &&
        !result.hasExitCode && result.exceptionCode == 0xc0000005u &&
        (result.reason == Reason::ReadLauncher ||
         (result.reason >= Reason::ReadLauncherStartup && result.reason <= Reason::ReadLauncherApi));
}

// Preserve a caught read if the process closes before normal outcome publication.
// Only launcher faults carry a site. The Geometry Dash game-engine observation
// uses the existing component category and needs no extra checkpoint fields.
inline bool CanCheckpointRead(const Result& result, uint16_t site) noexcept
{
    if (site) return HasLauncherReadEvidence(result);
    return result.title == Title::GeometryDash && result.outcome == Outcome::Crash &&
        result.architecture == Architecture::X64 && result.phase >= Phase::GuestExecution &&
        !result.hasExitCode && result.exceptionCode == 0xc0000005u &&
        result.reason == Reason::ReadGameEngine;
}

// A terminal engine read on the x64 entry worker is already recorded.
// Its callbacks and graphics state can still belong to other guest threads.
inline bool NeedsIsolatedCrashRecovery(const Result& result) noexcept
{
    return result.architecture == Architecture::X64 && result.outcome == Outcome::Crash &&
           result.reason == Reason::ReadGameEngine && result.exceptionCode == 0xc0000005u;
}

inline bool Recent(const Result& result, uint64_t now)
{
    return result.recordedAtSeconds && now >= result.recordedAtSeconds &&
           now - result.recordedAtSeconds < 72 * 60 * 60;
}

inline Result Finish(Result result, bool userQuit, bool crashed, bool didExit, uint32_t code)
{
    const bool accessReason = (result.reason >= Reason::AccessRead && result.reason <= Reason::ReadAfterGlProbe) ||
                              (result.reason >= Reason::ReadLauncherStartup && result.reason <= Reason::ReadLauncherApi);
    if (!crashed) {
        if (accessReason) result.reason = Reason::None;
        result.exceptionCode = 0;
    }
    if (userQuit) {
        result.outcome = Outcome::UserQuit;
        result.reason = Reason::None;
        result.exceptionCode = 0;
    } else if (crashed) {
        result.outcome = Outcome::Crash;
        if (!accessReason || result.exceptionCode != 0xc0000005u)
            result.reason = Reason::GuestException;
    } else if (result.reason != Reason::None) {
        result.outcome = result.phase < Phase::GuestExecution ? Outcome::LaunchFailed : Outcome::RuntimeFailed;
    } else if (didExit) {
        result.outcome = code ? Outcome::ErrorExit : Outcome::CleanExit;
        result.hasExitCode = true;
        result.exitCode = code;
    } else {
        result.outcome = Outcome::Unknown;
        result.reason = Reason::MissingExitEvidence;
    }
    return result;
}

inline std::string VersionString(uint64_t packageVersion)
{
    std::string version;
    for (const unsigned shift : {48u, 32u, 16u, 0u}) {
        if (!version.empty()) version += '.';
        version += std::to_string((packageVersion >> shift) & 0xffffu);
    }
    return version;
}

inline std::string ToJson(const Result& result)
{
    std::string json = R"({"schema":"nexia.session-outcome/1","packageVersion":")";
    json += VersionString(result.packageVersion);
    const auto field = [&json](std::string_view key, std::string_view value) {
        json += "\",\"";
        json += key;
        json += "\":\"";
        json += value;
    };
    field("title", Name(result.title, TitleNames));
    field("outcome", Name(result.outcome, OutcomeNames));
    field("phase", Name(result.phase, PhaseNames));
    field("architecture", Name(result.architecture, ArchitectureNames));
    field("reason", Name(result.reason, ReasonNames));
    json += "\",\"exitCode\":";
    json += result.hasExitCode ? std::to_string(result.exitCode) : "null";
    json += ",\"exceptionCode\":";
    json += result.exceptionCode ? std::to_string(result.exceptionCode) : "null";
    json += ",\"missingApi\":";
    json += result.missingApi ? "true}\n" : "false}\n";
    return json;
}

// A single atomic value commits the winning thread's status and kind before
// any thread can observe an exit request and wake the native runner.
enum class NativeEnd : uint8_t { Unreported, Exit, Fault, RuntimeFailure };

struct NativeResult {
    NativeEnd kind = NativeEnd::Unreported;
    uint32_t code = 0;
    Reason reason = Reason::None;
    ghcollect::TraceEvent crtAbort = ghcollect::TraceEvent::None;
};

class NativeExitSignal {
public:
    void Reset() noexcept { packed.store(0); }

    bool Request(NativeEnd kind, uint32_t code, Reason reason = Reason::None) noexcept
    {
        if (kind == NativeEnd::Unreported) return false;
        uint64_t previous = 0;
        const uint64_t next = (uint64_t(reason) << 40) | (uint64_t(kind) << 32) | code;
        return packed.compare_exchange_strong(previous, next);
    }

    NativeResult Read() const noexcept
    {
        const auto value = packed.load();
        return {static_cast<NativeEnd>((value >> 32) & 0xff), static_cast<uint32_t>(value),
                static_cast<Reason>(value >> 40)};
    }

    bool Requested() const noexcept { return packed.load() != 0; }

private:
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    std::atomic<uint64_t> packed{};
};

// Fixed-size private checkpoint. A CRC rejects partial or corrupt records.
// The export always serializes enum labels and numbers from the typed result.
inline constexpr size_t CheckpointBytes = 38;
// Exit codes are present only on clean/error exits. A crash can use this
// otherwise empty word for the exact build-local site. Older readers keep the
// same record size, version, checksum and public exitCode=null semantics.
inline constexpr uint32_t CheckpointSiteTag = 0x4e530000u;
inline constexpr uint32_t CheckpointMagic = 0x3153454eu; // NES1

inline std::string Checkpoint(const Result& result)
{
    std::string bytes;
    const auto put = [&bytes](uint64_t value, unsigned width) {
        for (unsigned i = 0; i < width; ++i)
            bytes += static_cast<char>((value >> (8 * i)) & 0xff);
    };
    put(CheckpointMagic, 4);
    put(static_cast<uint8_t>(result.outcome), 1);
    put(static_cast<uint8_t>(result.phase), 1);
    put(static_cast<uint8_t>(result.architecture), 1);
    put(static_cast<uint8_t>(result.title), 1);
    put(static_cast<uint8_t>(result.reason), 1);
    put(static_cast<unsigned>(result.hasExitCode) | (static_cast<unsigned>(result.missingApi) << 1) |
        (static_cast<unsigned>(result.shareArmed) << 2), 1);
    put(result.packageVersion, 8);
    const auto codeWord = result.launcherSite && HasLauncherReadEvidence(result)
        ? CheckpointSiteTag | result.launcherSite : result.exitCode;
    put(codeWord, 4);
    put(result.exceptionCode, 4);
    put(result.recordedAtSeconds, 8);
    put(ghzip::Crc32(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()), 4);
    return bytes;
}

inline bool Restore(std::span<const uint8_t> bytes, Result& result)
{
    if (bytes.size() != CheckpointBytes) return false;
    const auto* p = bytes.data();
    if (ghzip::Rd32(p) != CheckpointMagic ||
        ghzip::Crc32(p, CheckpointBytes - 4) != ghzip::Rd32(p + CheckpointBytes - 4))
        return false;
    if (p[4] >= OutcomeNames.size() || p[5] >= PhaseNames.size() ||
        p[6] >= ArchitectureNames.size() || p[7] >= TitleNames.size() ||
        p[8] >= ReasonNames.size() || p[9] > 7)
        return false;
    Result read;
    read.outcome = static_cast<Outcome>(p[4]);
    read.phase = static_cast<Phase>(p[5]);
    read.architecture = static_cast<Architecture>(p[6]);
    read.title = static_cast<Title>(p[7]);
    read.reason = static_cast<Reason>(p[8]);
    read.hasExitCode = (p[9] & 1) != 0;
    read.missingApi = (p[9] & 2) != 0;
    read.shareArmed = (p[9] & 4) != 0;
    read.packageVersion = ghzip::Rd32(p + 10) | (uint64_t(ghzip::Rd32(p + 14)) << 32);
    read.exitCode = ghzip::Rd32(p + 18);
    read.exceptionCode = ghzip::Rd32(p + 22);
    read.recordedAtSeconds = ghzip::Rd32(p + 26) | (uint64_t(ghzip::Rd32(p + 30)) << 32);
    if (!read.hasExitCode && (read.exitCode & 0xffff0000u) == CheckpointSiteTag) {
        if (!HasLauncherReadEvidence(read) || !(read.exitCode & 0xffff)) return false;
        read.launcherSite = static_cast<uint16_t>(read.exitCode);
        read.exitCode = 0;
    }
    if (read.outcome == Outcome::InProgress) {
        read.outcome = Outcome::Interrupted;
        read.reason = Reason::MissingExitEvidence;
        read.hasExitCode = false;
        read.exitCode = read.exceptionCode = 0;
    }
    if (read.hasExitCode != (read.outcome == Outcome::CleanExit || read.outcome == Outcome::ErrorExit) ||
        (read.exceptionCode && read.outcome != Outcome::Crash))
        return false;
    result = read;
    return true;
}

} // namespace ghsession
