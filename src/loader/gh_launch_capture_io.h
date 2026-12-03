// Included after launcher primitives and the restricted inbox transport.
#pragma once
#include "gh_launch_capture.h"
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

static std::mutex g_luiCaptureMutex;
struct LuiCaptureRun {
    ghcapture::RunKey key{};
    uint64_t version = 0, startedSec = 0, startedTick = 0, automaticConsent = 0;
    std::atomic<bool> openAllowed{true}, expired{false};
    ghsession::Title title = ghsession::Title::Other;
    ghcapture::Outbox outbox;
    ghcapture::Status status = ghcapture::Status::Sending;
    bool worker = false, active = true;
};
static std::shared_ptr<LuiCaptureRun> g_luiCaptureRun;
static uint64_t g_luiCaptureArmTime = 0;
static bool g_luiCaptureSetupFailed = false;

static uint64_t LuiCaptureSeconds() noexcept
{
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    return ((uint64_t{now.dwHighDateTime} << 32) | now.dwLowDateTime) / 10000000;
}
static std::wstring LuiCaptureMarker() { return std::wstring(kLocalState) + L"NexiaCaptureNext.txt"; }

static bool LuiCaptureDisarmDisk()
{
    const auto path = LuiCaptureMarker();
    return DeleteFileW(path.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND ||
           ghrepo::WriteFileAtomic(path, "off\n");
}

static void LuiLoadLaunchCapture() noexcept
{
    try {
        std::vector<uint8_t> record;
        if (!ghrepo::ReadFileAll(LuiCaptureMarker(), record, 64) || record.empty()) return;
        const auto data = std::string_view(reinterpret_cast<const char*>(record.data()), record.size());
        const auto now = LuiCaptureSeconds();
        const auto armed = ghcapture::ArmTime(data, now);
        if (armed && !LuiCrashCollectionAllowed(g_luiCrashConsent.load())) {
            const std::lock_guard lock(g_luiCaptureMutex);
            g_luiCaptureArmTime = armed;
        } else LuiCaptureDisarmDisk();
    } catch (...) {}
}

// The one-shot consent marker survives a requested launcher restart. Its random
// run capability is generated only after consuming the marker and stays in RAM.
static bool LuiLaunchCaptureArm(bool enable) noexcept
{
    try {
        const std::lock_guard lock(g_luiCaptureMutex);
        if ((enable && LuiCrashCollectionAllowed(g_luiCrashConsent.load())) ||
            (g_luiCaptureRun && g_luiCaptureRun->active)) return false;
        if (!enable) {
            g_luiCaptureArmTime = 0;
            const bool ok = LuiCaptureDisarmDisk();
            g_luiCaptureSetupFailed = !ok;
            return ok;
        }
        const auto now = LuiCaptureSeconds();
        if (!now || !ghrepo::WriteFileAtomic(LuiCaptureMarker(), std::string(ghcapture::armPrefix) + std::to_string(now) + "\n"))
            return false;
        if (g_luiCaptureRun) g_luiCaptureRun->openAllowed.store(false);
        g_luiCaptureRun.reset();
        g_luiCaptureArmTime = now;
        g_luiCaptureSetupFailed = false;
        return true;
    } catch (...) { return false; }
}

// A suspended launch cannot refresh an expired inbox row on resume. Wall time
// detects a forward jump or a clock earlier than launch; the monotonic bound
// prevents a rollback within the interval from extending it.
static bool LuiCaptureFresh(LuiCaptureRun& run) noexcept
{
    if (run.expired.load()) return false;
    const auto now = LuiCaptureSeconds();
    const auto tick = GetTickCount64();
    if (now < run.startedSec || now - run.startedSec >= ghcapture::armLifetime ||
        tick < run.startedTick || tick - run.startedTick >= ghcapture::armLifetime * 1000) {
        run.expired.store(true);
        return false;
    }
    return true;
}

static ghcapture::Status LuiLaunchCaptureStatus() noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    if (g_luiCaptureArmTime) {
        const auto now = LuiCaptureSeconds();
        if (now >= g_luiCaptureArmTime && now - g_luiCaptureArmTime < ghcapture::armLifetime)
            return ghcapture::Status::Armed;
    }
    if (g_luiCaptureSetupFailed) return ghcapture::Status::Failed;
    return g_luiCaptureRun && LuiCaptureFresh(*g_luiCaptureRun) ? g_luiCaptureRun->status : ghcapture::Status::Off;
}

static void LuiRunCaptureSender(std::shared_ptr<LuiCaptureRun> run) noexcept
{
    for (;;) {
        std::optional<ghcapture::Stage> next;
        {
            const std::lock_guard lock(g_luiCaptureMutex);
            next = run->outbox.Next();
            if (!next) { run->worker = false; return; }
        }
        bool accepted = false;
        try {
            const auto body = ghcapture::ToJson(run->key, run->version, run->title, *next);
            const auto allowed = [&](uint64_t) noexcept {
                return LuiCaptureFresh(*run) && (next->close || (run->openAllowed.load() &&
                    (!run->automaticConsent || LuiCrashCollectionAllowed(run->automaticConsent))));
            };
            // The same gate runs again immediately before the HTTP send.
            accepted = ghcollect::PostPrivate(L"/v1/checkpoints", body, {}, allowed, 0).status == 204;
        } catch (...) {}
        const std::lock_guard lock(g_luiCaptureMutex);
        run->outbox.Complete(*next, accepted);
        if (next->close) run->status = accepted ? ghcapture::Status::Off : ghcapture::Status::Failed;
        else run->status = run->outbox.HasAcknowledgement() ? ghcapture::Status::Confirmed : ghcapture::Status::Failed;
    }
}

// Caller holds the capture lock. Network I/O is always on this one worker.
static void LuiKickCaptureSender(const std::shared_ptr<LuiCaptureRun>& run)
{
    if (run->worker) return;
    run->worker = true;
    try { std::thread(LuiRunCaptureSender, run).detach(); }
    catch (...) { run->worker = false; run->status = ghcapture::Status::Failed; }
}

// Clear a redundant one-shot marker on preference changes. An active silent
// capture loses permission to send game information immediately on opt-out.
// The close uses only its anonymous run key and fixed erasure fields.
static bool LuiResetCaptureForPreference(bool enable) noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    try {
        g_luiCaptureArmTime = 0;
        const auto& run = g_luiCaptureRun;
        if (run && (!enable || !run->automaticConsent)) {
            run->openAllowed.store(false);
            run->active = false;
            run->outbox.Close();
            LuiKickCaptureSender(run);
        }
        const bool ok = LuiCaptureDisarmDisk();
        g_luiCaptureSetupFailed = !ok;
        return ok;
    } catch (...) { return false; }
}

// Return true only for the manually armed preflight. Automatic sharing starts
// the same scoped checkpoint worker in the background and never delays Play.
static bool LuiBeginLaunchCapture() noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    const auto consent = g_luiCrashConsent.load();
    const bool automatic = LuiCrashCollectionAllowed(consent);
    const auto armed = std::exchange(g_luiCaptureArmTime, 0);
    if (!automatic && !armed) return false;
    try {
        const auto now = LuiCaptureSeconds();
        g_luiCaptureRun.reset();
        if (armed && !LuiCaptureDisarmDisk()) { g_luiCaptureSetupFailed = true; return !automatic; }
        if (!automatic && (now < armed || now - armed >= ghcapture::armLifetime)) return false;
        auto run = std::make_shared<LuiCaptureRun>();
        if (BCryptGenRandom(nullptr, run->key.data(), static_cast<ULONG>(run->key.size()),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
            g_luiCaptureSetupFailed = true;
            return !automatic;
        }
        run->version = GhOwnPackageVersion();
        run->title = ghsession::KnownTitle(g_launcherSelectedApp);
        run->startedSec = now;
        run->startedTick = GetTickCount64();
        run->automaticConsent = automatic ? consent : 0;
        g_luiCaptureRun = run;
        g_luiCaptureSetupFailed = false;
        LuiKickCaptureSender(run);
    } catch (...) { g_luiCaptureSetupFailed = true; }
    return !automatic;
}

static void LuiCapturePhase(ghsession::Phase phase, ghsession::Architecture arch) noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    const auto& run = g_luiCaptureRun;
    if (run && run->active && LuiCaptureFresh(*run) && run->outbox.Advance(phase, arch)) LuiKickCaptureSender(run);
}

// Keep a last-known phase after a failed reproduction. The explicit private
// failure report has its own delivery receipt. Clean/cancelled launches issue
// an idempotent close; a failed close naturally expires at the inbox's deadline.
static bool LuiFinishLaunchCapture(bool discard) noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    const auto& run = g_luiCaptureRun;
    if (!run || !run->active) return false;
    run->active = false;
    if (!LuiCaptureFresh(*run)) return false;
    if (discard || run->automaticConsent) {
        run->openAllowed.store(false);
        run->outbox.Close();
        LuiKickCaptureSender(run);
    }
    return !run->automaticConsent;  // only a manual arm grants a one-report send
}

static bool LuiCaptureCanRetry() noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    return g_luiCaptureRun && g_luiCaptureRun->active && LuiCaptureFresh(*g_luiCaptureRun) &&
           g_luiCaptureRun->status == ghcapture::Status::Failed && g_luiCaptureRun->outbox.CanRetry();
}

static bool LuiRetryCapture() noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    if (!g_luiCaptureRun || !g_luiCaptureRun->active || !LuiCaptureFresh(*g_luiCaptureRun) ||
        g_luiCaptureRun->status != ghcapture::Status::Failed || !g_luiCaptureRun->outbox.Retry()) return false;
    g_luiCaptureRun->status = ghcapture::Status::Sending;
    LuiKickCaptureSender(g_luiCaptureRun);
    return true;
}
