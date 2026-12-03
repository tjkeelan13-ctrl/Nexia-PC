#include "gh_crash_trace.h"
#include "gh_launcher_sites.h"
#include "gh_session_outcome.h"
#include <cassert>
#include <cstdio>
#include <thread>

int main()
{
    using namespace ghcollect;
    using E = TraceEvent;
    Trace trace;
    trace.Add(E::GuestRead);
    trace.Add(E::GuestRead);
    trace.Add(E::X86Begin);
    trace.Add(E::X86Failed);
    trace.Add(E::None);
    trace.Add(static_cast<E>(255));
    Trace decoded;
    assert(DecodeTrace(EncodeTrace(trace), decoded) && decoded == trace);

    ghsession::Result result;
    result.outcome = ghsession::Outcome::RuntimeFailed;
    const auto original = ghsession::ToJson(result);
    const auto withLog = WithTrace(original, trace);
    assert(withLog == original.substr(0, original.size()-2) +
           ",\"events\":[\"guest_read\",\"x86_begin\",\"x86_failed\"]}\n");
    assert(WithTrace(original, Trace{}) == original);

    // Untrusted stored bytes never become JSON strings, even when a tampered
    // pending file disguises a credential or a guest-provided path as a trace.
    for (std::string bytes : {std::string("token=private"), std::string("C:\\local"),
            std::string(17, '\1'), std::string(2, '\1'), std::string(1, '\0'), std::string(1, '\xff')}) {
        assert(!DecodeTrace(bytes, decoded));
        assert(decoded.Size() == 0 && WithTrace(original, decoded) == original);
    }
    assert(DecodeTrace("", decoded) && decoded.Size() == 0);
    Trace full;
    for (size_t i = 1; i <= Trace::Capacity; ++i) full.Add(static_cast<E>(i));
    assert(full.Size() == Trace::Capacity && WithTrace(original, full).size() < 1024);
    full.Add(E::X86Begin);
    assert(full.Size() == Trace::Capacity && full[0] == E::SteamEngineBegin &&
           full[Trace::Capacity-1] == E::X86Begin);
    assert(DecodeTrace(EncodeTrace(full), decoded) && decoded == full);

    full.SetLauncherSite(341);
    assert(DecodeTrace(EncodeTrace(full), decoded) && decoded == full);
    auto tagged = WithTrace(original, full);
    assert(tagged.find("{\"launcherSite\":341}") != tagged.npos);
    assert(tagged.size() < 1024);
    constexpr std::string_view map = "NexiaLauncherSites/1\n00001234 341 Bed_Input\n00003412 19 GhWindow\n";
    assert(ghentry::ExactLauncherSite(map, 0x1234).id == 341);
    assert(!ghentry::ExactLauncherSite(map, 0x1235).id);
    assert(!ghentry::ExactLauncherSite("NexiaLauncherSites/1\n00001234 10 not/a/path\n", 0x1234).id);
    assert(!ghentry::ExactLauncherSite("Other/1\n", 0x1234).id);

    SessionTrace log;
    const auto first = log.Begin();
    log.Record(first, E::ImageAllocated);
    log.Finish();
    log.Record(first, E::GuestExit);
    assert(log.Snapshot(first).Size() == 1);
    const auto second = log.Begin();
    assert(first && second && first != second && log.Snapshot(first).Size() == 0);
    // A worker from the previous game completes late during this run.
    std::thread late([&]{ log.Record(first, E::GuestException); });
    log.Record(second, E::X86Begin);
    late.join();
    log.Finish();
    assert(log.Snapshot(second).Size() == 1 && log.Snapshot(second)[0] == E::X86Begin);
    result.traceGeneration = second;
    assert(result.recordedAtSeconds == 0 && original == ghsession::ToJson(result));
    const auto checkpoint = ghsession::Checkpoint(result);
    ghsession::Result recovered;
    assert(ghsession::Restore({reinterpret_cast<const uint8_t*>(checkpoint.data()), checkpoint.size()}, recovered));
    assert(!recovered.traceGeneration && log.Snapshot(recovered.traceGeneration).Size() == 0);
    std::puts("Crash trace retention, session isolation and privacy tests passed");
}
