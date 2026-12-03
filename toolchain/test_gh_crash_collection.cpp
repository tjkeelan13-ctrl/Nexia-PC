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
    for (const auto outcome : {Outcome::Crash, Outcome::Interrupted, Outcome::LaunchFailed,
                               Outcome::RuntimeFailed, Outcome::ErrorExit})
        assert(ghcollect::Reportable(outcome));
    for (const auto outcome : {Outcome::InProgress, Outcome::CleanExit, Outcome::UserQuit, Outcome::Unknown})
        assert(!ghcollect::Reportable(outcome));

    ghsession::Result report;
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
