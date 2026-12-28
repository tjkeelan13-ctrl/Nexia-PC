#include "gh_crash_trace.h"
#include "gh_launcher_sites.h"
#include "gh_sdk_imports.h"
#include "gh_session_outcome.h"
#include <cassert>
#include <cstdio>
#include <thread>

int main()
{
    using namespace ghcollect;
    using E = TraceEvent;
    static_assert(static_cast<unsigned>(E::X86CrtAbort)==20); // preserve queued reports
    static_assert(CrtMarker("nexia_crt_assert_marker.extra")==E::None);
    for (const auto event : {E::X86CrtAbort,E::X86CrtAssert,E::X86CrtTerminate,E::X86CrtParameter,
                              E::X86CrtPurecall,E::X86CrtLength,E::X86CrtThread}) {
        Trace failure, restored;
        failure.Add(E::X86Begin);
        failure.Add(event);
        failure.Add(E::X86Returned);
        assert(DecodeTrace(EncodeTrace(failure),restored) && failure==restored);
        assert(WithTrace("{}",restored).find(TraceNames[static_cast<size_t>(event)])!=std::string::npos);
    }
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
    // The Steam bootstrap, another worker, a previous run, repeated window
    // creation and cleanup must not masquerade as guest startup milestones.
    const auto gd = log.Begin(true);
    log.Record(gd, E::WindowClassRegistered);
    log.Record(gd, E::EntryCalled);
    log.Record(second, E::WindowHandleReturned);
    log.Record(0, E::WindowClassRegistered);
    log.Record(gd, E::WindowClassRegistered);
    log.Record(gd, E::WindowHandleReturned);
    log.Record(gd, E::WindowClassRegistered);
    log.Record(gd, E::GuestException);
    const auto windowTrace = log.Snapshot(gd);
    assert(windowTrace.Size() == 4 && windowTrace[0] == E::EntryCalled &&
           windowTrace[1] == E::WindowClassRegistered && windowTrace[2] == E::WindowHandleReturned &&
           windowTrace[3] == E::GuestException);
    assert(DecodeTrace(EncodeTrace(windowTrace), decoded) && decoded == windowTrace);
    const auto windowJSON = WithTrace(original, windowTrace);
    assert(windowJSON.find(R"("entry_called","window_class_registered","window_handle_returned","guest_exception")") !=
           windowJSON.npos);
    const auto graphics = log.Begin(true);
    log.Record(graphics, E::GlDeviceContext);
    log.Record(graphics, E::EntryCalled);
    for (auto step : { E::GlDeviceContext, E::GlPixelFormat, E::GlCurrent, E::GlSwap, E::GlCurrent, E::GlSwap })
        log.Record(graphics, step);
    assert(log.Snapshot(graphics).Size() == 5);
    assert(WithTrace(original, log.Snapshot(graphics)).find(
        R"("entry_called","gl_device_context","gl_pixel_format","gl_current","gl_swap")") != std::string::npos);
    for (auto step : { E::X86AssertGameUi, E::X86AssertVgui, E::X86AssertInput, E::X86AssertEngine, E::X86AssertFiles }) {
        Trace t;
        t.Add(step);
        assert(DecodeTrace(EncodeTrace(t), decoded) && t == decoded);
    }
    const auto handoff = log.Begin(true);
    for (auto step : { E::EntryCalled, E::GlDeviceContext, E::GlPixelFormat, E::GlCurrent, E::GlCurrent,
                       E::GlDeviceContext, E::GlDeviceContext, E::GlPixelFormat, E::GlCurrent,
                       E::GlSwap, E::GlDeviceContext, E::GlPixelFormat, E::GlCurrent, E::GuestException })
        log.Record(handoff, step);
    const auto two = log.Snapshot(handoff);
    assert(two.Size() == 9 && DecodeTrace(EncodeTrace(two),decoded) && two==decoded);
    assert(WithTrace(original,two).find(
        R"("gl_second_dc","gl_second_format","gl_second_current","gl_swap","guest_exception")") != std::string::npos);
    const auto beforeWindow = log.Begin(true);
    log.Record(beforeWindow, E::EntryCalled);
    log.Record(beforeWindow, E::GuestException);
    log.Record(beforeWindow, E::WindowHandleReturned);
    assert(log.Snapshot(beforeWindow).Size() == 2);
    const auto other = log.Begin();
    log.Record(other, E::EntryCalled);
    log.Record(other, E::WindowHandleReturned);
    log.Record(other, E::GlSwap);
    assert(log.Snapshot(other).Size() == 1);
    const auto catalog = SdkImports::Parse("NexiaSdkImports/1\na.dll!Foo\nb32.dll!GetBarW\n");
    assert(catalog.Find("A.DLL!Foo") == 1 && catalog.Find("b32.dll!GetBarW") == 2);
    for (const auto label : {"A.DLL!foo", "a.dll!PrivateMod", "path/a.dll!Foo", "#41", ""})
        assert(catalog.Find(label) == 0);
    for (const auto invalid : {"NexiaSdkImports/1\na.dll!Foo", "NexiaSdkImports/1\na.dll!1abc\n",
                               "NexiaSdkImports/1\na.dll!Foo\na.dll!Foo\n", "bad\na.dll!Foo\n"})
        assert(SdkImports::Parse(invalid).Find("a.dll!Foo") == 0);
    const auto withImport = log.Begin();
    log.RecordSdkImport(withImport, 90);
    assert(log.Snapshot(withImport).SdkImport() == 0);
    log.Record(withImport, E::EntryCalled);
    log.RecordSdkImport(0, 9);
    log.RecordSdkImport(second, 9);
    assert(!log.Snapshot(withImport).SdkImport());
    log.RecordSdkImport(withImport, 42);
    log.RecordSdkImport(withImport, 0);
    log.RecordSdkImport(withImport, 89);
    log.Record(withImport, E::GuestExit);
    log.RecordSdkImport(withImport, 999);
    assert(log.Snapshot(withImport).SdkImport() == 89);
    assert(WithTrace(original, log.Snapshot(withImport)).find(R"({"sdkImport":89})") != std::string::npos);
    full.SetSdkImport(256);
    full.SetLauncherSite(513);
    assert(DecodeTrace(EncodeTrace(full), decoded) && decoded == full);
    assert(!DecodeTrace(std::string("\xfe\0\0", 3), decoded));
    const auto both = WithTrace(original, full);
    assert(std::count(both.begin()+both.find('['), both.end(), ',') == Trace::Capacity-1);
    assert(both.find(R"({"launcherSite":513},{"sdkImport":256})") != both.npos);
    result.traceGeneration = second;
    assert(result.recordedAtSeconds == 0 && original == ghsession::ToJson(result));
    const auto checkpoint = ghsession::Checkpoint(result);
    ghsession::Result recovered;
    assert(ghsession::Restore({reinterpret_cast<const uint8_t*>(checkpoint.data()), checkpoint.size()}, recovered));
    assert(!recovered.traceGeneration && log.Snapshot(recovered.traceGeneration).Size() == 0);
    std::puts("Crash trace retention, session isolation and privacy tests passed");
}
