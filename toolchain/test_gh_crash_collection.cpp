#include "gh_crash_delivery.h"

#include <cassert>

int main()
{
    assert(ghcollect::ParseConsent(ghcollect::InitialSharingRecord(true, true, 40)) == 40);
    assert(ghcollect::InitialSharingRecord(true, false, 40).empty());
    assert(ghcollect::InitialSharingRecord(false, true, 40).empty());
    assert(ghcollect::InitialSharingRecord(true, true, 0).empty());
    assert(!ghcollect::ParseConsent("off\n"));
    using ghcollect::ConsentActive;
    using ghcollect::ParseConsent;
    assert(!ConsentActive(0, 35));
    assert(!ConsentActive(36, 35));
    assert(ConsentActive(35, 35));
    assert(ConsentActive(1, 9'000'000));
    assert(ParseConsent("nexia.crash-sharing/1\n314159265\n") == 314159265);
    assert(!ParseConsent("off\n"));
    assert(!ParseConsent("nexia.crash-sharing/1\n-1\n"));
    assert(!ParseConsent("nexia.crash-sharing/1\n12\n13\n"));
    assert(!ParseConsent("nexia.crash-sharing/1\n12"));
    assert(!ParseConsent("nexia.crash-sharing/1\n18446744073709551616\n"));

    using ghcollect::ParseEndpoint;
    constexpr auto endpoint = ParseEndpoint(L"https://intake.example/v1/crashes");
    static_assert(endpoint.host == L"intake.example" && endpoint.path == L"/v1/crashes");
    for (const auto url : {L"http://intake.example/v1/crashes", L"https://intake.example:443/v1/crashes",
                           L"https://user@intake.example/v1/crashes", L"https://intake.example/v1/crashes?q=1",
                           L"https://intake.example/v1/crashes#more", L"https://intake.example/v1%2fcrashes",
                           L"https://intake.example//v1/crashes", L"https://intake.example/v1/../crashes",
                           L"https://intake.example/", L"https://intake.example"})
        assert(!ParseEndpoint(url));

    using ghsession::Outcome;
    using ghsession::Reason;
    ghsession::Result report;
    for (const auto outcome : {Outcome::Crash, Outcome::Interrupted, Outcome::LaunchFailed,
                               Outcome::RuntimeFailed, Outcome::ErrorExit}) {
        report.outcome = outcome;
        assert(ghcollect::Reportable(report));
    }
    for (const auto outcome : {Outcome::InProgress, Outcome::CleanExit, Outcome::UserQuit, Outcome::Unknown}) {
        report.outcome = outcome;
        assert(!ghcollect::Reportable(report));
    }
    report.outcome = Outcome::Unknown;
    report.reason = Reason::MissingExitEvidence;
    assert(ghcollect::Reportable(report));
    report.reason = Reason::RuntimeFailure;
    assert(!ghcollect::Reportable(report));
    report.reason = Reason::MissingExitEvidence;
    report.shareArmed = true;
    report.recordedAtSeconds = 200;
    constexpr uint64_t consent = ghcollect::kFileTimeTicksPerSecond * 100 + 1;
    constexpr uint64_t now = 220;
    const ghcollect::Pending pending{consent, report};
    const auto encoded = ghcollect::EncodePending(pending);
    const auto bytes = [](std::string_view s) {
        return std::span{reinterpret_cast<const uint8_t*>(s.data()), s.size()};
    };
    assert(encoded.size() == ghcollect::kPendingBytes);
    const auto restored = ghcollect::DecodePending(bytes(encoded), consent, now);
    assert(restored && restored->report.recordedAtSeconds == 200 && restored->report.reason == Reason::MissingExitEvidence);
    assert(!ghcollect::DecodePending(bytes(encoded), 0, now));
    assert(!ghcollect::DecodePending(bytes(encoded), consent + 1, now));
    assert(!ghcollect::DecodePending(bytes(encoded), consent, 199));
    assert(ghcollect::DecodePending(bytes(encoded), consent, 200 + 72 * 60 * 60 - 1));
    assert(!ghcollect::DecodePending(bytes(encoded), consent, 200 + 72 * 60 * 60));
    assert(!ghcollect::DecodePending(bytes(encoded).first(encoded.size() - 1), consent, now));
    auto corrupt = encoded;
    corrupt[0] ^= 1;
    assert(!ghcollect::DecodePending(bytes(corrupt), consent, now));
    const uint64_t laterConsent = consent + ghcollect::kFileTimeTicksPerSecond * 200;
    const ghcollect::Pending predatesConsent{laterConsent, report};
    assert(!predatesConsent.Eligible(laterConsent, 400));

    using ghcollect::CrashOutbox;
    using ghcollect::DeliveryState;
    const std::string id = "beef0001-1234-4444-8888-999900000001";
    const std::string second = "beef0001-1234-4444-8888-999900000002";
    assert(ghcollect::ValidReportId(id) && !ghcollect::ValidReportId("arbitrary text"));
    assert(!ghcollect::ValidReportId("beef0001-1234-5444-8888-999900000001"));
    assert(!ghcollect::ValidReportId("beef0001-1234-4444-4888-999900000001"));
    assert(ghcollect::AcceptedReceipt(201, id, id) && ghcollect::AcceptedReceipt(200, id, id));
    assert(!ghcollect::AcceptedReceipt(204, id, id) && !ghcollect::AcceptedReceipt(201, id, ""));
    assert(!ghcollect::AcceptedReceipt(200, id, second) && !ghcollect::AcceptedReceipt(400, id, id));
    ghcollect::Trace trace; trace.Add(ghcollect::TraceEvent::GuestRead);
    std::string disk;
    auto write = [&](const std::string& record){ disk = record; return true; };
    auto noDisk = [](const std::string&){ return false; };

    using ghsession::Reason;
    assert(!ghcollect::SteamSetupReport(70, Reason::None, 1, now, true));
    assert(!ghcollect::SteamSetupReport(70, Reason::GuestException, 1, now, true));
    for (auto failure : {Reason::SteamSetupBridgeMissing, Reason::SteamSetupStorage,
                         Reason::SteamSetupCacheContents, Reason::SteamSetupDownload, Reason::SteamSetupIntegrity,
                         Reason::SteamSetupMemory, Reason::SteamSetupWorker, Reason::SteamSetupBridgeLoad,
                         Reason::SteamLoginRuntime, Reason::SteamLoginLocalRecord, Reason::SteamLoginDisconnect,
                         Reason::SteamLoginConnect, Reason::SteamLoginConfirmation, Reason::SteamLoginAccountMismatch,
                         Reason::SteamLoginServices, Reason::SteamLoginUnfinished}) {
        const auto issue = ghcollect::SteamSetupReport(70, failure, 1, now, true);
        assert(issue && ghcollect::Reportable(*issue) && issue->title == ghsession::Title::HalfLife);
        assert(issue->phase == ghsession::Phase::Starting && issue->architecture == ghsession::Architecture::Unknown);
        auto invalid = *issue;
        invalid.exceptionCode = 1;
        assert(!ghcollect::Reportable(invalid));
        invalid = *issue;
        invalid.phase = ghsession::Phase::GuestExecution;
        assert(!ghcollect::Reportable(invalid));
    }
    for (auto reason : {Reason::SteamSetupStorage, Reason::SteamLoginConfirmation}) {
        for (bool automatic : {false, true}) {
            const auto setup = ghcollect::SteamSetupReport(12345678, reason, 1, now, automatic);
            assert(setup && setup->title == ghsession::Title::Other);
            CrashOutbox setupBox;
            std::string journal;
            const auto persist = [&](const std::string& data) { journal = data; return true; };
            setupBox.Observe(*setup, trace, id, false);
            assert(setupBox.View(now).state == DeliveryState::Ready && journal.empty());
            assert(setupBox.Queue(automatic ? consent : 0, now, false, persist) == automatic);
            if (!automatic) {
                assert(journal.empty() && !setupBox.Begin(0, now));
                assert(setupBox.Queue(0, now, true, persist));
            }
            CrashOutbox loaded;
            assert(loaded.Restore(bytes(journal), automatic ? consent : 0, now));
            auto ready = loaded.Begin(automatic ? consent : 0, now);
            assert(ready && ready->id == id && !ready->trace.Size() && !ready->trace.LauncherSite());
            const auto body = ghcollect::WithTrace(ghsession::ToJson(ready->report), ready->trace);
            assert(body.find(ghsession::Name(reason, ghsession::ReasonNames)) != body.npos && body.find("events") == body.npos &&
                   body.find("12345678") == body.npos && body.find("\"exceptionCode\":null") != body.npos);
        }
    }

    // A called SDK import survives retry of the typed report. No name or
    // call argument is part of the journal or network representation.
    for (bool called : {false, true}) {
        auto stopped = report;
        stopped.title = ghsession::Title::GarrysMod;
        stopped.architecture = ghsession::Architecture::X64;
        stopped.phase = ghsession::Phase::FramePresented;
        stopped.outcome = ghsession::Outcome::ErrorExit;
        stopped.hasExitCode = true;
        stopped.exitCode = 1;
        stopped.missingApi = called;
        ghcollect::Trace evidence;
        evidence.SetSdkImport(41);
        CrashOutbox initial, retry;
        initial.Observe(stopped, evidence, id, false);
        std::string journal;
        assert(initial.Queue(0, now, true, [&](const auto& data) { journal = data; return true; }));
        assert(retry.Restore(bytes(journal), 0, now));
        auto request = retry.Begin(0, now);
        assert(request && request->trace.SdkImport() == (called ? 41 : 0));
    }

    // Simulate process loss between a confirmed launcher fault and journaling the
    // private request. Replay has no worker trace. Keep the site without turning
    // it into an exit code, and keep the receipt/body stable across another restart.
    {
        auto crash = report;
        crash.outcome = ghsession::Outcome::Crash;
        crash.architecture = ghsession::Architecture::X64;
        crash.reason = ghsession::Reason::ReadLauncherStartup;
        crash.exceptionCode = 0xc0000005u;
        crash.hasExitCode = false;
        crash.exitCode = 0;
        crash.launcherSite = 341;
        const auto checkpoint = ghsession::Checkpoint(crash);
        ghsession::Result restored;
        assert(checkpoint.size() == ghsession::CheckpointBytes);
        assert(ghsession::Restore(bytes(checkpoint), restored) && restored.launcherSite == 341 && !restored.exitCode);
        auto old = restored;
        old.launcherSite = 0;
        assert(ghcollect::SameIncident(old, restored));
        CrashOutbox replay;
        replay.Observe(restored, {}, id, true);
        std::string journal;
        assert(replay.Queue(0, now, true, [&](const auto& data) { journal = data; return true; }));
        CrashOutbox reopened;
        assert(reopened.Restore(bytes(journal), 0, now));
        reopened.Observe(old, {}, second, true);
        const auto request = reopened.Begin(0, now);
        assert(request && request->id == id && request->trace.LauncherSite() == 341);
        const auto body = ghcollect::WithTrace(ghsession::ToJson(request->report), request->trace);
        assert(body.find("\"exitCode\":null") != body.npos &&
               body.find("\"events\":[{\"launcherSite\":341}]") != body.npos);

        // Full process loss with only an in-progress phase stays an interruption.
        crash.outcome = ghsession::Outcome::InProgress;
        crash.reason = ghsession::Reason::None;
        crash.exceptionCode = 0;
        assert(ghsession::Restore(bytes(ghsession::Checkpoint(crash)), restored));
        assert(restored.outcome == ghsession::Outcome::Interrupted && restored.launcherSite == 0);
        ghcollect::Trace stale;
        stale.SetLauncherSite(341);
        CrashOutbox interrupted;
        interrupted.Observe(restored, stale, id, true);
        assert(interrupted.Queue(0, now, true, [](const auto&) { return true; }));
        const auto partial = interrupted.Begin(0, now);
        assert(partial && !partial->trace.LauncherSite());

        // All real 32-bit game exit codes, including the private tag prefix,
        // retain their original meaning on pre-existing and new checkpoints.
        crash.outcome = ghsession::Outcome::ErrorExit;
        crash.hasExitCode = true;
        crash.exitCode = ghsession::CheckpointSiteTag | 55;
        assert(ghsession::Restore(bytes(ghsession::Checkpoint(crash)), restored));
        assert(restored.exitCode == crash.exitCode && !restored.launcherSite);
    }

    CrashOutbox slot;
    assert(slot.View(now).state == DeliveryState::Empty);
    report.shareArmed = false;
    slot.Observe(report, trace, id, false);
    assert(slot.View(now).state == DeliveryState::Ready && disk.empty());
    assert(!slot.Queue(consent, now, false, write)); // a new opt-in cannot authorize an old report
    assert(!slot.Queue(0, now, true, noDisk) && slot.View(now).state == DeliveryState::StorageError);
    assert(!slot.Begin(0, now)); // never transmit if queue persistence failed
    assert(slot.Queue(0, now, true, write) && slot.View(now).state == DeliveryState::Queued);
    const auto first = slot.Begin(0, now);
    assert(first && first->id == id && first->trace == trace && slot.View(now).state == DeliveryState::Sending);
    assert(slot.Queue(0, now, true, write) && !slot.Begin(0, now));
    slot.End(id, 201, "", write);
    assert(slot.View(now).state == DeliveryState::Retry && slot.View(now).receipt.empty());
    assert(!slot.Begin(0, now));
    assert(slot.Queue(0, now, true, write) && slot.Begin(0, now)); // retry without restarting
    const std::string ambiguousDisk = disk;
    slot.End(id, 200, id, noDisk); // real ack; if receipt write fails the same ID is retried
    assert(slot.View(now).state == DeliveryState::Sent && slot.View(now).receipt == id);

    CrashOutbox recovered;
    assert(recovered.Restore(bytes(ambiguousDisk), 0, now));
    auto replay = recovered.Begin(0, now);
    assert(replay && replay->trace == trace && replay->id == id);
    report.shareArmed = true;
    recovered.Observe(report, {}, second, true); // the mutable consent bit and local trace do not change identity
    assert(recovered.View(now).state == DeliveryState::Sending);
    recovered.End(id, 200, id, write);
    CrashOutbox confirmed;
    assert(confirmed.Restore(bytes(disk), 0, now));
    assert(confirmed.View(now).receipt == id && !confirmed.Begin(0, now));
    assert(confirmed.Queue(0, now, true, write) && !confirmed.Begin(0, now));

    // A repeated failure within the same clock second is still a distinct live incident.
    confirmed.Observe(report, {}, second, false);
    assert(confirmed.View(now).state == DeliveryState::Ready && confirmed.Queue(consent, now, false, write));
    const auto autoSend = confirmed.Begin(consent, now);
    assert(autoSend && autoSend->id == second && confirmed.SendingAutomatic());
    assert(confirmed.RevokeAutomatic(write));
    confirmed.End(second, 201, second, write); // stale completion may not mark the current incident sent
    assert(confirmed.View(now).state == DeliveryState::Ready && confirmed.View(now).receipt.empty());
    assert(confirmed.Queue(0, now, true, write));
    assert(confirmed.Begin(0, now) && !confirmed.SendingAutomatic());

    auto newerReport = report;
    newerReport.recordedAtSeconds++;
    const std::string third = "beef0001-1234-4444-8888-999900000003";
    confirmed.Observe(newerReport, trace, third, false);
    assert(confirmed.Queue(consent, now, false, write) && !confirmed.Begin(consent, now));
    assert(confirmed.View(now).state == DeliveryState::Queued);
    confirmed.End(second, 201, second, write);
    assert(confirmed.View(now).state == DeliveryState::Queued && confirmed.View(now).receipt.empty());
    auto newer = confirmed.Begin(consent, now);
    assert(newer && newer->id == third);
    confirmed.End(third, 503, {}, write);
    assert(confirmed.View(now).state == DeliveryState::Retry);
    assert(confirmed.View(now + 72 * 3600).state == DeliveryState::Expired);
    CrashOutbox expired;
    assert(expired.Restore(bytes(disk), consent, now + 72 * 3600) && !expired.Begin(consent, now));
    CrashOutbox deliberate;
    deliberate.Observe(report, trace, {}, false); // failed entropy can recover on deliberate retry
    assert(!deliberate.Queue(0, now, true, write));
    deliberate.RecoverMissingId([&]{ return id; });
    assert(deliberate.Queue(consent, now, false, write));
    assert(!deliberate.Queue(consent, now, true, noDisk)); // failed consent change retains the prior policy
    assert(deliberate.Queue(consent, now, true, write));
    assert(deliberate.RevokeAutomatic(write)); // this report has independent one-shot consent
    assert(deliberate.Begin(0, now) && !deliberate.SendingAutomatic());

    CrashOutbox full;
    auto item = report;
    std::string serial = id;
    for (unsigned n = 0; n < 8; ++n) {
        serial.back() = char('0' + n);
        full.Observe(item, trace, serial, false);
        assert(full.Queue(0, now, true, write));
        const auto offline = full.Begin(0, now);
        assert(offline && offline->id == serial);
        full.End(serial, 0, {}, write);
    }
    const std::string ninth = "beef0001-1234-4444-8888-999900000009";
    full.Observe(item, trace, ninth, false);
    full.RetryAuthorized();
    assert(!full.Queue(0, now, true, write) && full.View(now).state == DeliveryState::StorageError);
    const auto oldest = full.Begin(0, now);
    assert(oldest);
    full.End(oldest->id, 201, oldest->id, write);
    assert(full.View(now).state == DeliveryState::Queued);
    CrashOutbox reloadedFull;
    assert(reloadedFull.Restore(bytes(disk), 0, now));
    unsigned delivered = 0;
    while (const auto nextQueued = reloadedFull.Begin(0, now)) {
        assert(nextQueued->id != oldest->id);
        if (++delivered == 8) assert(nextQueued->id == ninth);
        reloadedFull.End(nextQueued->id, 201, nextQueued->id, write);
    }
    assert(delivered == 8);
    auto damaged = disk; damaged[10] ^= 1;
    assert(!expired.Restore(bytes(damaged), consent, now));
    assert(!expired.Restore(bytes(disk).first(7), consent, now));

    report = {};
    report.packageVersion = 0x0000000100020008;
    report.title = ghsession::Title::GeometryDash;
    report.outcome = Outcome::Crash;
    report.phase = ghsession::Phase::FramePresented;
    report.exceptionCode = 0xc0000005;
    const auto json = ghsession::ToJson(report);
    assert(json.size() <= ghcollect::kMaxBody);
    assert(json == "{\"schema\":\"nexia.session-outcome/1\",\"packageVersion\":\"0.1.2.8\","
                   "\"title\":\"geometry-dash\",\"outcome\":\"crash\",\"phase\":\"frame_presented\","
                   "\"architecture\":\"unknown\",\"reason\":\"none\",\"exitCode\":null,"
                   "\"exceptionCode\":3221225477,\"missingApi\":false}\n");
}
