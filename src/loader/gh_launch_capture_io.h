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
    uint64_t version = 0, permission = 0;
    ghsession::Title title = ghsession::Title::Other;
    ghcapture::Outbox outbox;
    ghcapture::Status status = ghcapture::Status::Sending;
    bool worker = false, active = true;
};
static std::shared_ptr<LuiCaptureRun> g_luiCaptureRun;
static std::atomic<uint64_t> g_luiCaptureOpenPermission{};
static uint64_t g_luiCaptureSequence = 0, g_luiCaptureArmTime = 0;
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
        if (const auto armed = ghcapture::ArmTime(data, now)) {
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
        if (g_luiCaptureRun && g_luiCaptureRun->active) return false;
        if (!enable) {
            g_luiCaptureArmTime = 0;
            const bool ok = LuiCaptureDisarmDisk();
            g_luiCaptureSetupFailed = !ok;
            return ok;
        }
        const auto now = LuiCaptureSeconds();
        if (!now || !ghrepo::WriteFileAtomic(LuiCaptureMarker(), std::string(ghcapture::armPrefix) + std::to_string(now) + "\n"))
            return false;
        g_luiCaptureRun.reset();
        g_luiCaptureArmTime = now;
        g_luiCaptureSetupFailed = false;
        return true;
    } catch (...) { return false; }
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
    return g_luiCaptureRun ? g_luiCaptureRun->status : ghcapture::Status::Off;
}

static bool LuiCaptureMayOpen(uint64_t permission) noexcept
{
    return permission && g_luiCaptureOpenPermission.load() == permission;
}
// Closing only erases the checkpoint for the specific, previously authorized
// random capability, even when the player has since armed a different run.
static bool LuiCaptureMayClose(uint64_t permission) noexcept { return permission != 0; }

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
            accepted = ghcollect::PostPrivate(L"/v1/checkpoints", body, {},
                next->close ? LuiCaptureMayClose : LuiCaptureMayOpen, run->permission).status == 204;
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

static bool LuiBeginLaunchCapture() noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    if (!g_luiCaptureArmTime) return false;
    const auto armed = std::exchange(g_luiCaptureArmTime, 0);
    try {
        const auto now = LuiCaptureSeconds();
        g_luiCaptureRun.reset();
        if (!LuiCaptureDisarmDisk()) { g_luiCaptureSetupFailed = true; return true; }
        if (now < armed || now - armed >= ghcapture::armLifetime) return false;
        auto run = std::make_shared<LuiCaptureRun>();
        if (BCryptGenRandom(nullptr, run->key.data(), static_cast<ULONG>(run->key.size()),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
            g_luiCaptureSetupFailed = true;
            return true;
        }
        run->version = GhOwnPackageVersion();
        run->title = ghsession::KnownTitle(g_launcherSelectedApp);
        run->permission = ++g_luiCaptureSequence;
        g_luiCaptureOpenPermission.store(run->permission);
        g_luiCaptureRun = run;
        g_luiCaptureSetupFailed = false;
        LuiKickCaptureSender(run);
    } catch (...) { g_luiCaptureSetupFailed = true; }
    return true;
}

static void LuiCapturePhase(ghsession::Phase phase, ghsession::Architecture arch) noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    const auto& run = g_luiCaptureRun;
    if (run && run->active && run->outbox.Advance(phase, arch)) LuiKickCaptureSender(run);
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
    if (discard) {
        g_luiCaptureOpenPermission.store(0);
        run->outbox.Close();
        LuiKickCaptureSender(run);
    }
    return true;
}

static bool LuiCaptureCanRetry() noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    return g_luiCaptureRun && g_luiCaptureRun->active;
}

static void LuiRetryCapture() noexcept
{
    const std::lock_guard lock(g_luiCaptureMutex);
    if (g_luiCaptureRun && g_luiCaptureRun->active) {
        g_luiCaptureRun->outbox.Retry();
        g_luiCaptureRun->status = ghcapture::Status::Sending;
        LuiKickCaptureSender(g_luiCaptureRun);
    }
}
