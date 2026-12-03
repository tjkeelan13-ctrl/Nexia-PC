// Native Windows: exact Xbox backend uses its own unique, temporary backing file.
#include "gh_memory_experiment_win.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <atomic>
#include "gh_repo.h"
#define GH_NEXIA_CRASH_COLLECTION_TEST
#include "gh_crash_collection.h"

// Only the transport is simulated. This exercises activation, the Windows file
// timestamp, atomic outbox, background worker and confirmation seen by the UI.
static std::wstring kLocalState;
static std::atomic<uint64_t> g_luiCrashConsent = 0;
static uint64_t LuiCrashCollectionClock() {
    FILETIME t{};
    GetSystemTimeAsFileTime(&t);
    return (uint64_t{t.dwHighDateTime} << 32) | t.dwLowDateTime;
}
static bool LuiCrashCollectionAllowed(uint64_t c) { return c && c == g_luiCrashConsent.load(); }
static uint64_t GhOwnPackageVersion() { return 0x10002001a; }
static std::string LuiNewCrashId() {
    static int n = 0;
    return "10000000-0000-4000-8000-00000000000" + std::to_string(++n);
}

namespace ghcollect {
constexpr auto kMemoryRoute = L"/v1/memory-experiments";
struct HttpResponse { unsigned status; std::string receipt; };
static std::atomic<unsigned> calls = 0;
static std::atomic<bool> withholdReceipt = false;
static std::string lastId, lastBody;
template<class Allowed>
static HttpResponse PostPrivate(std::wstring_view route, std::string_view body, const std::string& id,
                                Allowed allowed, uint64_t grant, uint64_t version)
{
    assert(route == kMemoryRoute && !body.empty() && allowed(grant) && version == GhOwnPackageVersion());
    lastId = id;
    lastBody = body;
    ++calls;
    return {201, calls == 1 || withholdReceipt ? "" : id}; // an HTTP success without its receipt is still unconfirmed
}
}
#include "gh_memory_report_io.h"

static void WaitForDelivery() {
    const auto deadline = GetTickCount64() + 8000;
    for (;;) {
        {
            std::lock_guard lock(ghmemreport::inbox.mutex);
            if (!ghmemreport::inbox.worker) return;
        }
        assert(GetTickCount64() < deadline);
        Sleep(1);
    }
}
static void CheckSavedDelivery(const ghmemexp::Result& measured)
{
    const auto file = kLocalState + L"NexiaMemoryExperiment.json";
    auto quick = measured;
    quick.target = ghmemexp::QuickBytes;
    quick.verified = quick.evicted = quick.target;
    quick.lz4Pages = 2016;
    quick.rawPages = 32;
    quick.written = quick.read = quick.rawPages * ghmemexp::PageBytes + quick.lz4Pages * 4096;
    assert(ghrepo::WriteFileAtomic(file, ghmemexp::Json(quick)));
    ghmemreport::LoadSaved(); // prior-build result while opt-out remains local
    assert(!ghcollect::calls && ghmemreport::View().canSend);
    g_luiCrashConsent.store(1); // opt-in predates the prior build's result
    ghmemreport::LoadSaved();
    WaitForDelivery();
    assert(ghcollect::calls == 1 && ghmemreport::View().canSend);
    {
        std::lock_guard lock(ghmemreport::inbox.mutex);
        ghmemreport::inbox.loaded = false;
        ghmemreport::inbox.journal = {}; // activate again from the on-disk state
    }
    ghmemreport::LoadSaved();
    WaitForDelivery();
    assert(ghcollect::calls == 2 && !ghmemreport::View().canSend);
    assert(ghmemreport::View().text.find(L"10000000-0000-4000-8000-000000000001") != std::wstring::npos);
    ghmemreport::LoadSaved();
    assert(ghcollect::calls == 2);
    g_luiCrashConsent.store(0);
    assert(ghrepo::WriteFileAtomic(file, ghmemexp::Json(measured)));
    ghmemreport::LoadSaved();
    assert(ghcollect::calls == 2 && ghmemreport::View().canSend);
    ghmemreport::LoadSaved(true);
    WaitForDelivery();
    assert(ghcollect::calls == 3 && !ghmemreport::View().canSend);
    // With automatic sharing off, keep the latest result of each size.
    // An unacknowledged quick Send must remain reachable after saving a full
    // result, even if the launcher exits and reconstructs its journal first.
    ++quick.readMs;
    assert(ghrepo::WriteFileAtomic(file, ghmemexp::Json(quick)));
    ghmemreport::LoadSaved();
    ghcollect::withholdReceipt = true;
    ghmemreport::LoadSaved(true, ghmemexp::QuickBytes);
    WaitForDelivery();
    assert(ghcollect::calls == 4 && ghmemreport::View(ghmemexp::QuickBytes).canSend);
    const auto quickId = ghcollect::lastId, quickBody = ghcollect::lastBody;
    auto full = measured;
    ++full.readMs;
    assert(ghrepo::WriteFileAtomic(file, ghmemexp::Json(full)));
    ghmemreport::LoadSaved();
    {
        std::lock_guard lock(ghmemreport::inbox.mutex);
        ghmemreport::inbox.loaded = false;
        ghmemreport::inbox.journal = {};
    }
    ghmemreport::LoadSaved();
    assert(ghcollect::calls == 4 && ghmemreport::View(ghmemexp::QuickBytes).canSend &&
           ghmemreport::View(ghmemexp::FullBytes).canSend);
    ghcollect::withholdReceipt = false;
    ghmemreport::LoadSaved(true, ghmemexp::FullBytes);
    WaitForDelivery();
    assert(ghcollect::calls == 5 && ghcollect::lastId != quickId && ghcollect::lastBody != quickBody);
    assert(!ghmemreport::View(ghmemexp::FullBytes).canSend && ghmemreport::View(ghmemexp::QuickBytes).canSend);
    ghmemreport::LoadSaved(true, ghmemexp::QuickBytes);
    WaitForDelivery();
    assert(ghcollect::calls == 6 && ghcollect::lastId == quickId && ghcollect::lastBody == quickBody);
    assert(!ghmemreport::View(ghmemexp::FullBytes).canSend && !ghmemreport::View(ghmemexp::QuickBytes).canSend);
    ghmemreport::LoadSaved(true, ghmemexp::QuickBytes);
    assert(ghcollect::calls == 6);
    // Neither run has been submitted or even granted consent. Saving a second
    // size must leave the first available for an explicit Send, without
    // scheduling the other one.
    ++quick.writeMs;
    ++full.writeMs;
    assert(ghrepo::WriteFileAtomic(file, ghmemexp::Json(quick)));
    ghmemreport::LoadSaved();
    assert(ghrepo::WriteFileAtomic(file, ghmemexp::Json(full)));
    ghmemreport::LoadSaved();
    assert(ghcollect::calls == 6 && ghmemreport::View(ghmemexp::QuickBytes).canSend &&
           ghmemreport::View(ghmemexp::FullBytes).canSend);
    ghmemreport::LoadSaved(true, ghmemexp::QuickBytes);
    WaitForDelivery();
    assert(ghcollect::calls == 7 && ghcollect::lastBody + "\n" == ghmemexp::Json(quick));
    assert(!ghmemreport::View(ghmemexp::QuickBytes).canSend && ghmemreport::View(ghmemexp::FullBytes).canSend);
    assert(std::filesystem::remove(file));
    assert(std::filesystem::remove(ghmemreport::OutboxPath()));
}
int wmain(int argc, wchar_t** argv)
{
    using namespace ghmemexp;
    namespace fs = std::filesystem;
    assert(argc == 2);
    fs::path root(argv[1]);
    assert(fs::create_directory(root));
    Result r;
    {
        ConsoleStorage io(root.wstring());
        assert(io.Open(FullBytes) == State::Writing);
        bool visitedHigh = false;
        r = Run(FullBytes, io, [&](Result& sample, bool resident) {
            if (resident && sample.state == State::Reading && sample.verified == WindowBytes) visitedHigh = true;
            return sample.state;
        });
        assert(visitedHigh && r.state == State::Verified && r.verified == FullBytes && r.evicted == FullBytes);
        assert(r.peakCommitted == WindowBytes && r.written == r.read && r.written <= BackingLimit(FullBytes));
        assert(r.rawPages == FullBytes / WindowBytes && r.lz4Pages == FullBytes / PageBytes - r.rawPages);
    }
    assert(fs::is_empty(root));
    kLocalState = root.wstring() + L"\\";
    CheckSavedDelivery(r);
    assert(fs::is_empty(root) && fs::remove(root));
    std::fputs(Json(r).c_str(), stdout);
}
