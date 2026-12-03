#include "gh_json.h"
#include "gh_session_outcome.h"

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
    Result started;
    started.title = KnownTitle(70);
    started.phase = Phase::GuestExecution;
    started.architecture = Architecture::X86Native;
    started.packageVersion = (uint64_t{1} << 48) | (uint64_t{2} << 32) | (uint64_t{65535} << 16) | 4;
    started.recordedAtSeconds = 800000;
    started.missingApi = true;
    started.shareArmed = true;
    assert(started.title == Title::HalfLife && KnownTitle(322170) == Title::GeometryDash);
    assert(KnownTitle(4000) == Title::Other);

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

    std::puts("Guest session outcomes, native exit publication and checkpoint validation passed");
}
