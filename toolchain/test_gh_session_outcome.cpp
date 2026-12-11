#include "gh_json.h"
#include "gh_dialog_focus.h"
#include "gh_read_fault.h"
#include "x86/gh_x86_import_evidence.h"

#include <cassert>
#include <cstdio>
#include <thread>

using namespace ghsession;

static std::span<const uint8_t> Bytes(std::string_view text)
{
    return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

int main()
{
    // Restart / report / close rows, and the checkpoint's optional retry row.
    // Exercise the same controller and directional actions used by the modal.
    {
        using enum ghdialog::Command;
        ghdialog::Focus focus;
        ghinput::MenuController pad;
        auto tick = [&](uint16_t buttons, int16_t x, int16_t y, int rows) {
            static uint32_t now = 0;
            return focus.Apply(pad.Poll({buttons, x, y, true}, {}, ++now), rows);
        };
        assert(tick(ghinput::A, 0, 0, 3) == None);  // held on entry
        assert(tick(0, 0, 0, 3) == None);
        assert(tick(ghinput::DpadDown, 0, 0, 3) == None && focus.Row() == 1);
        assert(tick(ghinput::A, 0, 0, 3) == Select && focus.Row() == 1);
        assert(tick(0, -25000, 0, 3) == None && focus.Row() == 0);
        assert(tick(0, 25000, 0, 3) == None && focus.Row() == 1);
        assert(tick(0, 0, -25000, 3) == None && focus.Row() == 2);
        assert(tick(ghinput::A | ghinput::B, 0, 0, 3) == Back);  // B never selects Close
        assert(tick(0, 0, 0, 3) == None);
        assert(tick(ghinput::A, 0, 0, 1) == None && focus.Row() == 0);  // row vanished
        assert(tick(0, 0, 25000, 1) == None && focus.Row() == 0);
        assert(tick(ghinput::A, 0, 0, 1) == Select);
        assert(focus.Apply(ghinput::Down | ghinput::Open, 3) == None && focus.Row() == 1);
        assert(focus.Apply(ghinput::Up, 3) == None && focus.Row() == 0);
        assert(focus.Apply(ghinput::Open, 0) == None);
    }
    // Both x86 backends and x64 publish into the same final UI decision.
    for (const auto arch : {Architecture::X86Native, Architecture::X86Interpreter, Architecture::X64}) {
        Result active{};
        active.architecture = arch;
        active.phase = Phase::GuestExecution;
        assert(NormalReturn(Finish(active, false, false, true, 0).outcome));
        assert(NormalReturn(Finish(active, true, false, false, 0).outcome));
        assert(!NormalReturn(Finish(active, false, false, true, 1).outcome));
        assert(!NormalReturn(Finish(active, false, true, true, 0).outcome));
        assert(!NormalReturn(Finish(active, false, false, false, 0).outcome));
        active.reason = Reason::RuntimeFailure;
        assert(!NormalReturn(Finish(active, false, false, true, 0).outcome));
    }
    GuideQuitDeadline deadline;
    assert(!deadline.Ready(false, 90000, false, false)); // background game can be silent indefinitely
    assert(!deadline.Ready(true, 90001, false, false));
    assert(!deadline.Ready(true, 90001 + GuideQuitDeadline::GraceMs - 1, false, false));
    assert(!deadline.Ready(true, 95000, true, false));  // preserve failure handling
    assert(!deadline.Ready(true, 96000, false, true));  // queued/running downloads stay alive
    assert(deadline.Ready(true, 97000, false, false));
    assert(!deadline.Ready(false, 98000, false, false));
    assert(!deadline.Ready(true, 98001, false, false));
    using ghentry::ReadLauncherApiGroup;
    assert(ReadLauncherApiGroup("GetModuleFileNameW") == Reason::ReadLauncherModule);
    assert(ReadLauncherApiGroup("CreateWindowExW") == Reason::ReadLauncherWindow);
    assert(ReadLauncherApiGroup("GetRawInputData") == Reason::ReadLauncherInput);
    assert(ReadLauncherApiGroup("ChangeDisplaySettingsExW") == Reason::ReadLauncherGraphics);
    assert(ReadLauncherApiGroup("CreateFile2") == Reason::ReadLauncherFile);
    assert(ReadLauncherApiGroup("GetTickCount") == Reason::ReadLauncherApi);
    using ghx86::MissingImportReason;
    assert(MissingImportReason("KERNEL32.DLL", "SomeFunction") == Reason::NativeMissingSystem);
    assert(MissingImportReason("api-ms-win-crt-heap-l1-1-0.dll", "malloc") == Reason::NativeMissingCrt);
    assert(MissingImportReason("opengl32.dll", "wglExample") == Reason::NativeMissingGraphics);
    assert(MissingImportReason("winmm.dll", "waveOutExample") == Reason::NativeMissingAudio);
    assert(MissingImportReason("winmm.dll", "joyExample") == Reason::NativeMissingInput);
    assert(MissingImportReason("user32.dll", "GetRawInputData") == Reason::NativeMissingInput);
    assert(MissingImportReason("wsock32.dll", "#10") == Reason::NativeMissingNetwork);
    assert(MissingImportReason("steam_api.dll", "SteamAPI_Init") == Reason::NativeMissingSteam);
    assert(MissingImportReason("private-name.dll", "Credential-like-text") == Reason::NativeMissingImport);
    assert(ghx86::LocalImportLabel("Example.dll", "#32") == "Example.dll!#32");
    assert(ghx86::LocalImportLabel("C:/Private/Example.dll", "#32").empty());
    assert(ghx86::LocalImportLabel("Example.dll", "field\nvalue").empty());
    Result started;
    started.title = KnownTitle(70);
    started.phase = Phase::GuestExecution;
    started.architecture = Architecture::X86Native;
    started.packageVersion = (uint64_t{1} << 48) | (uint64_t{2} << 32) | (uint64_t{65535} << 16) | 4;
    started.recordedAtSeconds = 800000;
    started.missingApi = true;
    started.shareArmed = true;
    assert(started.title == Title::HalfLife && KnownTitle(322170) == Title::GeometryDash);
    assert(KnownTitle(4000) == Title::GarrysMod);
    assert(KnownTitle(0) == Title::Other && KnownTitle(4001) == Title::Other);

    auto clean = Finish(started, false, false, true, 0);
    assert(clean.outcome == Outcome::CleanExit && clean.hasExitCode && !clean.exitCode && clean.missingApi);
    auto failed = Finish(started, false, false, true, static_cast<uint32_t>(-999));
    assert(failed.outcome == Outcome::ErrorExit && failed.hasExitCode);
    assert(Finish(started, false, false, false, 0).outcome == Outcome::Unknown);

    started.exceptionCode = 0xc0000005u;
    const auto crash = Finish(started, false, true, false, 0);
    assert(crash.outcome == Outcome::Crash && crash.reason == Reason::GuestException);
    assert(!crash.hasExitCode && crash.exceptionCode == 0xc0000005u);
    const auto quit = Finish(started, true, true, true, 3);
    assert(quit.outcome == Outcome::UserQuit && !quit.hasExitCode && !quit.exceptionCode);
    started.exceptionCode = 0;
    started.reason = Reason::RuntimeFailure;
    assert(Finish(started, false, false, false, 0).outcome == Outcome::RuntimeFailed);
    started.phase = Phase::MappingImage;
    assert(Finish(started, false, false, false, 0).outcome == Outcome::LaunchFailed);

    Result recovered;
    auto checkpoint = Checkpoint(started);
    assert(checkpoint.size() == CheckpointBytes && Restore(Bytes(checkpoint), recovered));
    assert(recovered.outcome == Outcome::Interrupted && recovered.phase == Phase::MappingImage);
    assert(recovered.reason == Reason::MissingExitEvidence && recovered.shareArmed);
    assert(recovered.recordedAtSeconds == started.recordedAtSeconds);
    assert(!Recent(recovered, started.recordedAtSeconds - 1));
    assert(Recent(recovered, started.recordedAtSeconds + 72 * 60 * 60 - 1));
    assert(!Recent(recovered, started.recordedAtSeconds + 72 * 60 * 60));
    assert(!Restore(Bytes(checkpoint).first(checkpoint.size() - 1), recovered));
    checkpoint[9] ^= 0x04;
    assert(!Restore(Bytes(checkpoint), recovered));
    assert(Restore(Bytes(Checkpoint(crash)), recovered) && recovered.exceptionCode == crash.exceptionCode);
    for (const Reason reason : {Reason::AccessRead, Reason::AccessWrite, Reason::AccessExecute,
                                Reason::MainImageAccessRead, Reason::MainImageAccessWrite, Reason::MainImageAccessExecute,
                                Reason::ReadGraphicsLibrary, Reason::ReadAudioLibrary, Reason::ReadGameEngine, Reason::ReadSteamLibrary,
                                Reason::ReadLauncher, Reason::ReadSystemLibrary, Reason::ReadAfterGlProbe,
                                Reason::ReadLauncherStartup, Reason::ReadLauncherWindow, Reason::ReadLauncherInput,
                                Reason::ReadLauncherGraphics, Reason::ReadLauncherModule, Reason::ReadLauncherFile,
                                Reason::ReadLauncherApi}) {
        Result observed = started;
        observed.reason = reason;
        observed.exceptionCode = 0xc0000005u;
        const auto detailed = Finish(observed, false, true, false, 0);
        assert(detailed.outcome == Outcome::Crash && detailed.reason == reason);
        assert(Restore(Bytes(Checkpoint(detailed)), recovered) && recovered.reason == reason);
        assert(ToJson(detailed).find(Name(reason, ReasonNames)) != std::string::npos);
        const auto exited = Finish(observed, false, false, true, 0);
        assert(exited.outcome == Outcome::CleanExit && exited.reason == Reason::None && !exited.exceptionCode);
        assert(Finish(observed, true, true, false, 0).reason == Reason::None);
        observed.exceptionCode = 0xc000001du;
        assert(Finish(observed, false, true, false, 0).reason == Reason::GuestException);
    }
    // Normal publication may never run if the host dies during cleanup.
    // An already classified Geometry Dash fault survives the disk round trip.
    auto gd = Result{};
    gd.title = Title::GeometryDash;
    gd.architecture = Architecture::X64;
    gd.phase = Phase::GuestExecution;
    gd.outcome = Outcome::Crash;
    gd.reason = Reason::ReadGameEngine;
    gd.exceptionCode = 0xc0000005u;
    assert(NeedsIsolatedCrashRecovery(gd));
    auto normal = gd;
    normal.outcome = Outcome::CleanExit;
    assert(!NeedsIsolatedCrashRecovery(normal));
    normal = gd;
    normal.architecture = Architecture::X86Native;
    assert(!NeedsIsolatedCrashRecovery(normal));
    assert(CanCheckpointRead(gd, 0) && !CanCheckpointRead(gd, 4));
    assert(Restore(Bytes(Checkpoint(gd)), recovered) && recovered.outcome == Outcome::Crash &&
           recovered.reason == gd.reason && recovered.exceptionCode == gd.exceptionCode && !recovered.launcherSite);
    auto wrong = gd;
    wrong.title = Title::Other; assert(!CanCheckpointRead(wrong, 0));
    wrong = gd; wrong.architecture = Architecture::X86Native; assert(!CanCheckpointRead(wrong, 0));
    wrong = gd; wrong.phase = Phase::MappingImage; assert(!CanCheckpointRead(wrong, 0));
    wrong = gd; wrong.exceptionCode = 0; assert(!CanCheckpointRead(wrong, 0));
    wrong = gd; wrong.reason = Reason::ReadLauncher; assert(!CanCheckpointRead(wrong, 0));
    assert(CanCheckpointRead(wrong, 4));
    auto gmodCrash = crash;
    gmodCrash.title = KnownTitle(4000);
    assert(Restore(Bytes(Checkpoint(gmodCrash)), recovered) && recovered.title == Title::GarrysMod);
    assert(ToJson(recovered).find(R"("title":"garrys-mod")") != std::string::npos);
    auto consumed = crash;
    consumed.shareArmed = false;
    assert(Restore(Bytes(Checkpoint(consumed)), recovered) && !recovered.shareArmed);
    assert(recovered.recordedAtSeconds == crash.recordedAtSeconds);

    const std::string json = ToJson(crash);
    ghjson::Value parsed;
    std::string error;
    assert(json.size() < 512 && ghjson::Parse(json.data(), json.size(), parsed, error));
    assert(parsed.get("schema")->s == "nexia.session-outcome/1");
    assert(parsed.get("packageVersion")->s == "1.2.65535.4");
    assert(parsed.get("title")->s == "half-life" && parsed.get("outcome")->s == "crash");
    assert(parsed.get("phase")->s == "guest_execution");
    assert(parsed.get("exitCode")->isNull() && parsed.get("exceptionCode")->i == 0xc0000005u);
    assert(!parsed.get("shareArmed") && !parsed.get("recordedAtSeconds"));

    // Native worker and unhandled fault can race. The observed kind and code
    // must come from the same winning request, including clean zero exit.
    NativeExitSignal signal;
    for (int i = 0; i < 48; ++i) {
        signal.Reset();
        assert(!signal.Requested());
        std::jthread guest([&] { signal.Request(NativeEnd::Exit, 0); });
        std::jthread fault([&] { signal.Request(NativeEnd::Fault, 0xc0000005u); });
        guest.join();
        fault.join();
        assert(signal.Requested());
        const auto end = signal.Read();
        assert((end.kind == NativeEnd::Exit && end.code == 0) ||
               (end.kind == NativeEnd::Fault && end.code == 0xc0000005u));
        assert(!signal.Request(NativeEnd::RuntimeFailure, 5));
    }

    for (const Reason reason : {Reason::NativeMissingImport, Reason::NativeCallFrame, Reason::NativePointerWidth,
                                Reason::NativeThreadSetup, Reason::NativeWait, Reason::NativeUnreported,
                                Reason::NativeMissingCrt, Reason::NativeMissingSystem, Reason::NativeMissingGraphics,
                                Reason::NativeMissingAudio, Reason::NativeMissingInput, Reason::NativeMissingNetwork,
                                Reason::NativeMissingSteam}) {
        signal.Reset();
        std::jthread failure([&] { signal.Request(NativeEnd::RuntimeFailure, 7, reason); });
        std::jthread exit([&] { signal.Request(NativeEnd::Exit, 9); });
        failure.join();
        exit.join();
        const auto end = signal.Read();
        assert((end.kind == NativeEnd::RuntimeFailure && end.code == 7 && end.reason == reason) ||
               (end.kind == NativeEnd::Exit && end.code == 9 && end.reason == Reason::None));

        Result native = started;
        native.phase = Phase::GuestExecution;
        native.reason = reason;
        const auto stopped = Finish(native, false, false, false, 0);
        assert(stopped.outcome == Outcome::RuntimeFailed && stopped.reason == reason);
        assert(!stopped.hasExitCode && !stopped.exceptionCode);
        assert(Restore(Bytes(Checkpoint(stopped)), recovered) && recovered.reason == reason);
        assert(ToJson(stopped).find(Name(reason, ReasonNames)) != std::string::npos);
    }

    std::puts("Guest session outcomes, native exit publication and checkpoint validation passed");
}
