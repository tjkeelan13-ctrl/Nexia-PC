// Single last-run checkpoint, shared by the launcher result screen and opt-in
// diagnostic collection. The crash handler only records the numeric code.
#pragma once

static const wchar_t* const kSessionCheckpoint = L"gh_nexia_session_checkpoint.bin";
static std::mutex g_sessionOutcomeMutex;
static ghsession::Result g_sessionInProgress;
static std::optional<ghsession::Result> g_lastSessionOutcome;
static std::atomic<bool> g_sessionSharingArmed{false};
static bool g_sessionActive = false;

static bool GhSessionCaptureEnabled() noexcept
{
    return GhDiagnosticsEnabled() || g_sessionSharingArmed.load(std::memory_order_relaxed);
}

static uint64_t GhSessionTimeSeconds() noexcept
{
    FILETIME time{};
    GetSystemTimeAsFileTime(&time);
    return (uint64_t{time.dwHighDateTime} << 32 | time.dwLowDateTime) / 10000000;
}

static std::wstring GhSessionCheckpointPath()
{
    return std::wstring(kLocalState) + kSessionCheckpoint;
}

static bool GhWriteSessionCheckpoint(const ghsession::Result& result) noexcept
{
    try {
        return ghrepo::WriteFileAtomic(GhSessionCheckpointPath(), ghsession::Checkpoint(result));
    } catch (...) {
        return false;
    }
}

static void GhSetSessionSharingArmed(bool armed)
{
    std::lock_guard<std::mutex> lock(g_sessionOutcomeMutex);
    const bool wasArmed = g_sessionSharingArmed.exchange(armed, std::memory_order_relaxed);
    if (armed || !wasArmed) return;

    g_sessionInProgress.shareArmed = false;
    if (g_lastSessionOutcome) g_lastSessionOutcome->shareArmed = false;
    if (GhDiagnosticsEnabled()) {
        const auto* current = g_sessionActive ? &g_sessionInProgress
                              : g_lastSessionOutcome ? &*g_lastSessionOutcome : nullptr;
        if (current && GhWriteSessionCheckpoint(*current)) return;
    }
    DeleteFileW(GhSessionCheckpointPath().c_str());
    if (!GhDiagnosticsEnabled()) g_lastSessionOutcome.reset();
}

static void GhRestoreSessionOutcome()
{
    std::lock_guard<std::mutex> lock(g_sessionOutcomeMutex);
    const auto path = GhSessionCheckpointPath();
    std::vector<uint8_t> bytes;
    ghsession::Result previous;
    if (!GhSessionCaptureEnabled() ||
        !ghrepo::ReadFileAll(path, bytes, ghsession::CheckpointBytes) ||
        !ghsession::Restore(bytes, previous) ||
        !ghsession::Recent(previous, GhSessionTimeSeconds())) {
        DeleteFileW(path.c_str());
        return;
    }
    if (!g_sessionSharingArmed.load(std::memory_order_relaxed) && previous.shareArmed) {
        previous.shareArmed = false;
        if (!GhWriteSessionCheckpoint(previous)) DeleteFileW(path.c_str());
    }
    g_lastSessionOutcome = previous;
}

static std::optional<ghsession::Result> GhLastSessionOutcome()
{
    std::lock_guard<std::mutex> lock(g_sessionOutcomeMutex);
    if (!GhSessionCaptureEnabled() || !g_lastSessionOutcome) return std::nullopt;
    if (ghsession::Recent(*g_lastSessionOutcome, GhSessionTimeSeconds()))
        return g_lastSessionOutcome;
    g_lastSessionOutcome.reset();
    if (!g_sessionActive) DeleteFileW(GhSessionCheckpointPath().c_str());
    return std::nullopt;
}

[[maybe_unused]] static std::string GhLastSessionOutcomeJson()
{
    const auto result = GhLastSessionOutcome();
    return result ? ghsession::ToJson(*result) : std::string{};
}

// Claims local eligibility before attempting upload. A restart never queues
// a consumed checkpoint again. The previous run's original timestamp stays.
static std::optional<ghsession::Result> GhClaimLastSessionForSharing()
{
    std::lock_guard<std::mutex> lock(g_sessionOutcomeMutex);
    if (!g_sessionSharingArmed.load(std::memory_order_relaxed) || !g_lastSessionOutcome ||
        !g_lastSessionOutcome->shareArmed ||
        !ghsession::Recent(*g_lastSessionOutcome, GhSessionTimeSeconds()))
        return std::nullopt;
    const auto eligible = g_lastSessionOutcome;
    auto consumed = *eligible;
    consumed.shareArmed = false;
    if (!GhWriteSessionCheckpoint(g_sessionActive ? g_sessionInProgress : consumed)) return std::nullopt;
    g_lastSessionOutcome = consumed;
    return eligible;
}

static void GhStartSessionOutcome()
{
    std::lock_guard<std::mutex> lock(g_sessionOutcomeMutex);
    g_sessionActive = true;
    g_sessionMissingApi.store(false, std::memory_order_relaxed);
    g_sessionFailure.store(ghsession::Reason::None, std::memory_order_relaxed);
    g_sessionExceptionCode.store(0, std::memory_order_relaxed);
    g_sessionInProgress = {};
    g_sessionInProgress.title = ghsession::KnownTitle(g_launcherSelectedApp);
#ifdef GH_NEXIA_CRASH_COLLECTION_ENDPOINT
    g_sessionInProgress.traceGeneration = g_crashTrace.Begin(g_sessionInProgress.title == ghsession::Title::GeometryDash);
#endif
    g_sessionInProgress.packageVersion = GhOwnPackageVersion();
    g_sessionInProgress.recordedAtSeconds = GhSessionTimeSeconds();
    g_sessionInProgress.shareArmed = g_sessionSharingArmed.load(std::memory_order_relaxed);
#if defined(GH_NEXIA_CONSOLE_THEME) && defined(GH_PACKAGED_STEAM_LIBRARY)
    LuiHistoryBegin(g_launcherSelectedApp, g_sessionInProgress);
#endif
    if (GhSessionCaptureEnabled()) GhWriteSessionCheckpoint(g_sessionInProgress);
}

static void GhAdvanceSession(ghsession::Phase phase, ghsession::Architecture arch) noexcept
{
    std::lock_guard<std::mutex> lock(g_sessionOutcomeMutex);
    if (!g_sessionActive || phase <= g_sessionInProgress.phase) return;
    g_sessionInProgress.phase = phase;
    if (arch != ghsession::Architecture::Unknown) g_sessionInProgress.architecture = arch;
    g_sessionInProgress.missingApi = g_sessionMissingApi.load(std::memory_order_relaxed);
    g_sessionInProgress.recordedAtSeconds = GhSessionTimeSeconds();
#if defined(GH_NEXIA_CONSOLE_THEME) && defined(GH_PACKAGED_STEAM_LIBRARY)
    LuiHistoryUpdate(g_sessionInProgress, false);
#endif
    if (GhSessionCaptureEnabled()) GhWriteSessionCheckpoint(g_sessionInProgress);
#ifdef GH_NEXIA_CRASH_COLLECTION_ENDPOINT
    if (phase == ghsession::Phase::GuestExecution || phase == ghsession::Phase::FramePresented)
        LuiCapturePhase(phase, g_sessionInProgress.architecture);
#endif
}

#ifdef GH_NEXIA_CRASH_COLLECTION_ENDPOINT
// The SEH guard has already returned here. If the process shuts down in later
// cleanup, the next launch can recover this confirmed fault from the usual
// private checkpoint. Uncaught process loss still yields the last known phase.
static void GhCheckpointRead(ghsession::Reason reason, uint32_t code, uint16_t site) noexcept
{
    std::lock_guard lock(g_sessionOutcomeMutex);
    if (!g_sessionActive || g_guestUserQuit || !g_crashTraceWorker ||
        g_crashTraceWorker != g_sessionInProgress.traceGeneration) return;
    auto fault = g_sessionInProgress;
    fault.outcome = ghsession::Outcome::Crash;
    fault.reason = reason;
    fault.exceptionCode = code;
    if (!ghsession::CanCheckpointRead(fault, site)) return;
    fault.launcherSite = site;
    fault.recordedAtSeconds = GhSessionTimeSeconds();
    g_sessionInProgress = fault;
#if defined(GH_NEXIA_CONSOLE_THEME) && defined(GH_PACKAGED_STEAM_LIBRARY)
    LuiHistoryUpdate(fault, false);
#endif
    if (GhSessionCaptureEnabled()) GhWriteSessionCheckpoint(fault);
}
#endif

static ghsession::Result GhPublishSessionOutcome(bool confirmedLiveQuit)
{
    std::lock_guard<std::mutex> lock(g_sessionOutcomeMutex);
    g_sessionActive = false;
#ifdef GH_NEXIA_CRASH_COLLECTION_ENDPOINT
    g_crashTrace.Finish();
#endif
    g_sessionInProgress.reason = g_sessionFailure.load(std::memory_order_relaxed);
    g_sessionInProgress.exceptionCode = g_sessionExceptionCode.load(std::memory_order_relaxed);
    g_sessionInProgress.missingApi = g_sessionMissingApi.load(std::memory_order_relaxed);
    g_sessionInProgress.recordedAtSeconds = GhSessionTimeSeconds();
    // A timed-out Guide quit never reads exit evidence still owned by the live worker.
    const auto outcome = confirmedLiveQuit
        ? ghsession::Finish(g_sessionInProgress, true, false, false, 0)
        : ghsession::Finish(g_sessionInProgress, g_guestUserQuit, g_guestCrashed,
                            g_guestExited, static_cast<uint32_t>(g_guestExitCode));
    g_lastSessionOutcome = outcome;
#if defined(GH_NEXIA_CONSOLE_THEME) && defined(GH_PACKAGED_STEAM_LIBRARY)
    LuiHistoryUpdate(outcome, true);
#endif
    if (GhSessionCaptureEnabled()) GhWriteSessionCheckpoint(outcome);
    return outcome;
}

static const wchar_t* GhSessionTitle(ghsession::Outcome outcome)
{
    switch (outcome) {
        case ghsession::Outcome::CleanExit: return L"GAME EXITED";
        case ghsession::Outcome::ErrorExit: return L"GAME EXITED WITH AN ERROR";
        case ghsession::Outcome::LaunchFailed: return L"LAUNCH FAILED";
        case ghsession::Outcome::RuntimeFailed: return L"GAME STOPPED DURING EXECUTION";
        case ghsession::Outcome::Crash: return L"GAME CRASHED";
        default: return L"SESSION OUTCOME UNKNOWN";
    }
}
