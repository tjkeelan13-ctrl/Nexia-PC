#include "gh_crash_collection.h"

#include <cassert>

int main()
{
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

    ghcollect::DeliverySlot slot;
    slot.Replace(pending);
    assert(slot.HasNewerOrSame(pending));
    assert(!slot.Begin(0, now));
    const auto first = slot.Begin(consent, now);
    assert(first);
    assert(!slot.Begin(consent, now)); // duplicate while the same report is in flight
    assert(!slot.End(first->ticket, false));
    assert(!slot.Begin(consent, now)); // failure stays on disk, no same-process retry
    assert(slot.PendingExpired(consent, 200 + 72 * 60 * 60));

    ghcollect::DeliverySlot restarted;
    restarted.Replace(restored);
    const auto retry = restarted.Begin(consent, now);
    assert(retry && retry->pending.report.recordedAtSeconds == 200);
    auto replacement = pending;
    replacement.report.recordedAtSeconds = 201;
    assert(!restarted.HasNewerOrSame(replacement));
    restarted.Replace(replacement);
    assert(restarted.HasNewerOrSame(pending));
    assert(!restarted.Begin(consent, now)); // a newer report cannot race the active send
    assert(!restarted.End(retry->ticket, true)); // old 2xx cannot erase newer report on disk
    const auto next = restarted.Begin(consent, now);
    assert(next && next->pending.report.recordedAtSeconds == 201);
    assert(restarted.End(next->ticket, true));
    assert(!restarted.Begin(consent, now));

    restarted.Replace(pending);
    const auto oldConsent = restarted.Begin(consent, now);
    assert(oldConsent);
    restarted.Replace(std::nullopt); // consent revoked
    replacement.consent = consent + 1;
    restarted.Replace(replacement);
    assert(!restarted.End(oldConsent->ticket, true));
    assert(!restarted.Begin(consent, now));
    assert(restarted.Begin(consent + 1, now));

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
