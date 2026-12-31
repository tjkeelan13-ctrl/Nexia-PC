// Exercise the production capture sender with a fake clock, local marker and
// controllably slow transport. No requests leave this process.
#include "gh_launch_capture.h"
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

using ULONG = unsigned long;
struct FILETIME { uint32_t dwLowDateTime, dwHighDateTime; };
static std::atomic<uint64_t> clockSeconds{10000}, clockTicks{1000};
static uint64_t GetTickCount64() { return clockTicks.load(); }
static void GetSystemTimeAsFileTime(FILETIME* ft) {
    const auto n = clockSeconds * 10000000;
    *ft = {uint32_t(n), uint32_t(n >> 32)};
}
constexpr wchar_t kLocalState[] = L"fixture/";
static std::optional<std::string> marker;
static bool writable = true;
static bool DeleteFileW(const wchar_t*) {
    if (!marker || !writable) return false;
    marker.reset();
    return true;
}
constexpr int ERROR_FILE_NOT_FOUND = 2;
static int GetLastError() { return marker ? 5 : ERROR_FILE_NOT_FOUND; }
namespace ghrepo {
bool ReadFileAll(const std::wstring&, std::vector<uint8_t>& out, size_t limit) {
    if (!marker || marker->size() > limit) return false;
    out.assign(marker->begin(), marker->end());
    return true;
}
bool WriteFileAtomic(const std::wstring&, const std::string& value) {
    if (!writable) return false;
    marker = value;
    return true;
}
}
constexpr int BCRYPT_USE_SYSTEM_PREFERRED_RNG = 2;
static uint8_t generated = 0;
static int BCryptGenRandom(void*, uint8_t* out, ULONG size, int) {
    std::memset(out, ++generated, size);
    return 0;
}
static std::atomic<uint64_t> g_luiCrashConsent{0};
static bool LuiCrashCollectionAllowed(uint64_t c) { return c && c == g_luiCrashConsent.load(); }
static uint32_t g_launcherSelectedApp = 70;
static uint64_t GhOwnPackageVersion() { return (uint64_t{1} << 32) | (2 << 16) | 18; }

namespace ghcollect {
std::mutex gate;
std::condition_variable ready;
std::vector<std::string> bodies;
bool blockTransport = false;
unsigned begun = 0;
int reply = 204;
struct Response { int status; };
template<class Allowed>
Response PostPrivate(std::wstring_view path, std::string_view body, std::string_view id,
                     Allowed allowed, uint64_t permission) {
    std::unique_lock lock(gate);
    assert(path == L"/v1/checkpoints" && id.empty());
    ++begun;
    ready.notify_all();
    assert(ready.wait_for(lock, std::chrono::seconds(3), [] { return !blockTransport; }));
    if (!allowed(permission)) return {0};
    bodies.emplace_back(body);
    return {reply};
}
}
#include "gh_launch_capture_io.h"

static void waitForIdle()
{
    for (unsigned n = 0; n < 1000; ++n) {
        {
            const std::lock_guard lock(g_luiCaptureMutex);
            if (!g_luiCaptureRun || !g_luiCaptureRun->worker) return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    assert(false && "capture sender did not finish");
}
static void waitForAttempt(unsigned count)
{
    std::unique_lock lock(ghcollect::gate);
    assert(ghcollect::ready.wait_for(lock, std::chrono::seconds(3), [&] {return ghcollect::begun >= count;}));
}

#include "gh_live_sequence.h"
#include "gh_hl_campaign.h"
#include "gh_universal_input.h"

static void checkArrivalRoutes()
{
    using namespace ghtram;
    // Build a three-stop line in the documented x86 graph layout. The
    // distant stops require an intermediate waypoint in both directions.
    constexpr unsigned node=8400, edge=node+3*88, route=edge+4*24+3*16;
    std::vector<uint8_t> g(route+9+2*9);
    auto put=[&](unsigned off, unsigned n) {
        for (unsigned b=0;b<4;++b) g.at(off+b)=uint8_t(n>>(8*b));
    };
    put(0,16); put(4,1); put(8,1); put(12,1); put(28,3); put(32,4); put(36,9); put(8388,9);
    for (unsigned i=0;i<3;++i) {
        put(node+i*88,0x3f800000u+i);
        put(node+i*88+28,1);
        put(node+i*88+32,i==1 ? 2 : 1);
        put(node+i*88+36,i==2 ? 3 : i);
        put(node+i*88+52,i==0 ? 0 : (i==1 ? 3 : 4));
    }
    for (unsigned i=0;i<4;++i) {
        put(edge+i*24,(i+1)/2);
        put(edge+i*24+4,i==1 ? 0 : (i==2 ? 2 : 1));
        put(edge+i*24+16,2);
    }
    // Direct to self, repeat node 1. All direct. Repeat node 1, direct to self.
    const uint8_t table[]={255,1,1,253,1,255,255};
    std::copy(std::begin(table),std::end(table),g.begin()+route);
    const auto good=CheckRoutes(g);
    assert(good.land==3 && good.reachable==6 && good.complete() && !good.prefer(good));
    put(edge+2*24+16,1); // too narrow for a human
    const auto partial=CheckRoutes(g);
    assert(partial.reachable==4 && partial.usable() && !partial.complete() && partial.prefer(good) && !good.prefer(partial));
    put(edge+2*24+16,2);
    put(node,0x43800000u); // different waypoints, same count
    assert(!partial.prefer(CheckRoutes(g)));
    put(node,0x3f800000u);
    g[route+3]=2; g[route+4]=0; // next hop points back to self
    assert(CheckRoutes(g).reachable<6);
    std::copy(std::begin(table),std::end(table),g.begin()+route);
    for (size_t n=0;n<g.size();++n) assert(!CheckRoutes({g.data(),n}).usable());
    put(node+52,0xffffffffu);
    assert(CheckRoutes(g).prefer(good));
    put(node+52,0); put(edge+4,77);
    assert(!CheckRoutes(g).usable());
    put(edge+4,1); g[route]=128;
    assert(!CheckRoutes(g).usable());
    put(0,17); assert(!CheckRoutes(g).prefer(good)); // unknown version stays untouched

    assert(ArrivalMap(L"valve/MAPS/C0A0E.BSP")==true);
    assert(ArrivalMap(L"maps/c1a0.bsp")==false);
    assert(!ArrivalMap(L"maps/graphs/c0a0e.nod"));
    assert(!ArrivalMap(L"save/c0a0e.bsp"));
    assert(OfferChapter(70,true,true,ghsequence::Map::C0a0e,false));
    assert(!OfferChapter(70,true,false,ghsequence::Map::C0a0e,false));
    assert(!OfferChapter(70,true,true,ghsequence::Map::C1a0,false));
    assert(!OfferChapter(70,false,true,ghsequence::Map::C0a0e,false));
    assert(!OfferChapter(70,true,true,ghsequence::Map::C0a0e,true));
    assert(!OfferChapter(4000,true,true,ghsequence::Map::C0a0e,false));
    assert(ChapterButton(false,true,true,false,false)==ChapterChoice::Ask);
    assert(ChapterButton(false,true,true,true,false)==ChapterChoice::Stay);
    assert(ChapterButton(true,true,false,true,false)==ChapterChoice::Restart);
    assert(ChapterButton(true,true,false,true,true)==ChapterChoice::Cancel);
    assert(ChapterButton(true,false,false,true,false)==ChapterChoice::Cancel);
    assert(ChapterButton(false,false,true,false,false)==ChapterChoice::Stay);
    // OverlayTick resets the controller on entry to the confirmation page.
    // An A held into the page or across a disconnect must never accept it.
    ghinput::MenuController pad;
    auto confirm = [&](uint16_t buttons, bool connected = true) {
        const auto pulse = pad.PollButtons({buttons,0,0,connected},{},0);
        return ChapterButton(true,true,pulse & ghinput::X,pulse & ghinput::A,pulse & ghinput::B);
    };
    assert(confirm(ghinput::A)==ChapterChoice::Stay);
    assert(confirm(ghinput::A)==ChapterChoice::Stay);
    assert(confirm(0,false)==ChapterChoice::Stay);
    assert(confirm(ghinput::A)==ChapterChoice::Stay);
    assert(confirm(0)==ChapterChoice::Stay);
    assert(confirm(ghinput::A)==ChapterChoice::Restart);
    ArrivalClock clock;
    assert(clock.DelayUs(100000,true)==0);
    assert(clock.DelayUs(115000,true)==1667);
    assert(clock.DelayUs(133000,true)==334);
    assert(clock.DelayUs(175000,true)==0); // no catch-up
    assert(clock.DelayUs(179000,false)==0 && !clock.due);
    assert(clock.DelayUs(180000,true)==0);
    assert(clock.DelayUs(10000,true)==0);
}

static void checkTramCache()
{
    using namespace ghtram;
    assert(ArrivalGraph(LR"(VALVE\maps\graphs\c0A0e.NoD)"));
    assert(!ArrivalGraph(LR"(valve\maps\graphs\c0a0d.nod)"));
    assert(!ArrivalGraph(LR"(mod\maps\graphs\c0a0e.nod)"));
    assert(!ArrivalGraph(LR"(valve\maps\graphs\c0a0e.nod.bak)"));
    const std::string health = "sk_barney_health1\t\"35\"\r\nsk_barney_health2 42 // test\n"
                               "\"sk_barney_health3\" 7\n";
    assert(HasGuardDefaults(health));
    assert(HasGuardDefaults(health + "sk_barney_health3 25.0"));
    assert(!HasGuardDefaults(health + "sk_barney_health2 25oops"));
    assert(!HasGuardDefaults("//" + health));
    assert(!HasGuardDefaults(health + "sk_barney_health3 0"));
    assert(!HasGuardDefaults("sk_barney_health1 1\nsk_barney_health2 2\nsk_barney_health3 \"\""));
    // Synthetic layout. No map data is required.
    std::vector<uint8_t> bsp(124);
    const std::string nodes = "{\"classname\" \"info_node\"}\n{\"classname\" \"info_node\"}";
    bsp[0] = 30; bsp[4] = 124; bsp[8] = uint8_t(nodes.size());
    assert(!RebuildKey(bsp));
    bsp.insert(bsp.end(),nodes.begin(),nodes.end());
    auto first = RebuildKey(bsp);
    assert(first && first == RebuildKey(bsp));
    bsp[126] = 'x';
    assert(!RebuildKey(bsp)); // a string unrelated to the class is not a node
    bsp[126] = 'c';
    bsp.push_back(0);
    assert(RebuildKey(bsp) && first != RebuildKey(bsp)); // map changed outside entity lump
    bsp[0] = 29;
    assert(!RebuildKey(bsp));
    bsp[0] = 30; bsp[7] = 255;
    assert(!RebuildKey(bsp));
    bsp[7] = 0; bsp[11] = 255;
    assert(!RebuildKey(bsp));
    bsp[11] = 0; bsp[8] /= 2;
    assert(!RebuildKey(bsp)); // only one node in the declared entity lump
}

static void checkLiveSequence()
{
    using namespace ghsequence;
    Observer tracking;
    tracking.Open(L"maps/c0a0e.bsp", true, false);
    tracking.Note(ArrivalCache);
    tracking.Write(L"maps/graphs/c0a0e.nod",true);
    assert(!tracking.Details());
    assert(tracking.Snapshot().map == Map::Unseen);
    tracking.Begin(true);
    tracking.Note(HealthConfigured | ArrivalCache);
    tracking.Open(L"unrelated/skill.cfg",true,false);
    tracking.Open(L"unrelated/slot.sav",true,false);
    tracking.Write(L"maps/graphs/c0a0d.nod",false);
    assert(tracking.Details() == (HealthConfigured | ArrivalCache));
    tracking.Open(L"valve/skill.cfg",false,true);
    tracking.Open(L"valve/skill.cfg",false,false);
    tracking.Open(L"valve/SKILL.CFG",true,false);
    tracking.Open(L"valve/MODELS/barney.mdl",true,false);
    tracking.Open(L"valve/SAVE/private.sav",true,false);
    tracking.Open(L"unrelated/C0A0E.bsp", true, false);
    tracking.Open(L"maps/c0a0e.bsp", false, true);
    assert((tracking.Details() & ArrivalRead) == 0);
    assert(tracking.Snapshot().map == Map::Unseen);
    tracking.Open(LR"(X:\private-fixture\valve\MAPS\C0A0E.BSP)", true, false);
    tracking.Open(L"maps/graphs/c0a0a.nod", true, false);
    tracking.Open(L"graphs/c0a0e.nod", true, false);
    tracking.Open(L"maps/graphs/c0a0e.nod", false, false); // access denied is not absence
    assert(tracking.Snapshot().map == Map::C0a0e && tracking.Snapshot().graph == Graph::Unseen);
    tracking.Open(L"maps/graphs/c0a0e.nod", false, true);
    assert(tracking.Snapshot().graph == Graph::Missing);
    tracking.Write(L"maps/graphs/c0a0e.nod",false);
    tracking.Write(LR"(cache\MAPS\GRAPHS\C0A0E.NOD)",true);
    tracking.Open(L"maps/graphs/c0a0e.nod", true, false);
    tracking.Open(L"maps/graphs/c0a0e.nod", false, true);
    tracking.Open(L"maps/c0a0e.bsp", true, false);
    assert(tracking.Snapshot().graph == Graph::Opened);
    tracking.Open(L"MAPS/c1a0.bsp", true, false);
    assert(tracking.Snapshot().map == Map::C1a0 && tracking.Snapshot().graph == Graph::Unseen);
    tracking.Open(L"maps/private-custom-map.BSP", true, false);
    tracking.Open(L"maps/graphs/private-custom-map.nod", false, true);
    assert(tracking.Details() == (HealthConfigured | ArrivalCache | GuardRead | SkillRead | SkillMissing |
        SkillReadFailed | SaveRead | ArrivalWriteFailed | ArrivalWrite | ArrivalRead | ChapterRead));
    const auto json = Payload("0.1.2.95",tracking.Snapshot(),Present::Recent);
    assert(json == R"({"schema":"nexia.half-life-sequence/1","packageVersion":"0.1.2.95","mapRead":"other","graphRead":"unseen","presentation":"recent"})");
    assert(Presentation(10,10,15) == Present::Unseen && Presentation(10,110,100) == Present::Unseen);
    assert(Presentation(10,11,2011) == Present::Recent && Presentation(10,11,2012) == Present::Older);
    tracking.Begin(true);
    assert(!tracking.Details());
    tracking.Note(ChapterStart);
    assert(tracking.Details() == 512);
    tracking.Begin(false);
    assert(!tracking.Details());
    assert(!tracking.Enabled() && tracking.Snapshot().map == Map::Unseen);
}

int main()
{
    checkLiveSequence();
    checkTramCache();
    checkArrivalRoutes();
    using ghcapture::Status;
    using ghsession::Phase;
    using ghsession::Architecture;
    assert(ghcapture::ArmTime("nexia.capture-next/1\n10000\n", 10001) == 10000);
    assert(!ghcapture::ArmTime("nexia.capture-next/1\n10000\n", 9999));
    assert(!ghcapture::ArmTime("nexia.capture-next/1\n10000\n", 10000 + ghcapture::armLifetime));
    assert(!ghcapture::ArmTime("nexia.capture-next/1\n10000\n42\n", 10001));
    assert(!ghcapture::ArmTime("nexia.capture-next/1\nxx\n", 10001));
    assert(!LuiBeginLaunchCapture() && !LuiCaptureCanRetry());
    assert(LuiLaunchCaptureArm(true) && marker);
    { const std::lock_guard lock(g_luiCaptureMutex); g_luiCaptureArmTime = 0; }
    LuiLoadLaunchCapture(); // a title-specific host restart before guest handoff
    assert(LuiLaunchCaptureStatus() == Status::Armed);
    assert(LuiLaunchCaptureArm(false) && !marker && !LuiBeginLaunchCapture());

    assert(LuiLaunchCaptureArm(true));
    { const std::lock_guard lock(ghcollect::gate); ghcollect::blockTransport = true; }
    assert(LuiBeginLaunchCapture() && !marker);
    waitForAttempt(1);
    assert(LuiLaunchCaptureStatus() == Status::Sending && !LuiCaptureCanRetry() && !LuiRetryCapture());
    LuiCapturePhase(Phase::MappingImage, Architecture::X64); // not shareable
    LuiCapturePhase(Phase::GuestExecution, Architecture::X64);
    LuiCapturePhase(Phase::FramePresented, Architecture::X64);
    LuiCapturePhase(Phase::GuestExecution, Architecture::X86Native); // older phase ignored
    { const std::lock_guard lock(ghcollect::gate); ghcollect::blockTransport = false; }
    ghcollect::ready.notify_all();
    waitForIdle();
    assert(LuiLaunchCaptureStatus() == Status::Confirmed && ghcollect::bodies.size() == 2);
    const std::string open =
        R"({"schema":"nexia.launch-checkpoint/1","run":"01010101010101010101010101010101","packageVersion":"0.1.2.18","title":"half-life","phase":"starting","architecture":"unknown","event":"open"})";
    assert(ghcollect::bodies[0] == open);
    assert(ghcollect::bodies[1].find(R"("phase":"frame_presented","architecture":"x64")") != std::string::npos);
    assert(LuiFinishLaunchCapture(false)); // leave last-known phase after a failed reproduction
    assert(!LuiFinishLaunchCapture(false) && !LuiCaptureCanRetry());
    assert(!LuiBeginLaunchCapture() && ghcollect::bodies.size() == 2); // never track the next play

    assert(LuiLaunchCaptureArm(true));
    g_launcherSelectedApp = 4000;
    ghcollect::reply = 200;
    assert(LuiBeginLaunchCapture());
    waitForIdle();
    assert(LuiLaunchCaptureStatus() == Status::Failed && LuiCaptureCanRetry()); // only a committed 204 counts
    ghcollect::reply = 204;
    assert(LuiRetryCapture());
    waitForIdle();
    assert(LuiLaunchCaptureStatus() == Status::Confirmed);
    assert(!LuiRetryCapture() && LuiLaunchCaptureStatus() == Status::Confirmed);
    assert(ghcollect::bodies[2] == ghcollect::bodies[3] && ghcollect::bodies[2] != open);
    assert(ghcollect::bodies[2].find(R"("title":"garrys-mod")") != std::string::npos);

    // Cancel while a phase waits for its network request. The sender skips that
    // open, then erases server-side data with the original run's close capability.
    { const std::lock_guard lock(ghcollect::gate); ghcollect::blockTransport = true; }
    LuiCapturePhase(Phase::GuestExecution, Architecture::X86Native);
    waitForAttempt(5);
    assert(LuiFinishLaunchCapture(true));
    { const std::lock_guard lock(ghcollect::gate); ghcollect::blockTransport = false; }
    ghcollect::ready.notify_all();
    waitForIdle();
    assert(LuiLaunchCaptureStatus() == Status::Off && ghcollect::bodies.size() == 5);
    assert(ghcollect::bodies.back().ends_with(
        R"("packageVersion":"0.0.0.0","title":"other","phase":"starting","architecture":"unknown","event":"close"})"));
    assert(ghcollect::bodies.back().find("02020202020202020202020202020202") != std::string::npos);

    assert(LuiLaunchCaptureArm(true));
    writable = false;
    assert(LuiBeginLaunchCapture() && LuiLaunchCaptureStatus() == Status::Failed);
    assert(!LuiCaptureCanRetry() && ghcollect::bodies.size() == 5);
    writable = true;
    assert(LuiLaunchCaptureArm(false));
    assert(LuiLaunchCaptureArm(true));
    clockSeconds += ghcapture::armLifetime;
    assert(!LuiBeginLaunchCapture() && !marker && ghcollect::bodies.size() == 5);
    // A suspended game cannot reopen a row pruned by the server after 72h.
    assert(LuiLaunchCaptureArm(true) && LuiBeginLaunchCapture());
    waitForIdle();
    const auto beforeExpiry = ghcollect::bodies.size();
    clockSeconds += ghcapture::armLifetime;
    LuiCapturePhase(Phase::GuestExecution, Architecture::X64);
    assert(!LuiRetryCapture() && !LuiFinishLaunchCapture(true));
    assert(ghcollect::bodies.size() == beforeExpiry);
    // A wall-clock rollback cannot resurrect this permission.
    clockSeconds -= ghcapture::armLifetime;
    assert(LuiLaunchCaptureStatus() == Status::Off);
    assert(LuiLaunchCaptureArm(true) && LuiBeginLaunchCapture());
    waitForIdle();
    clockSeconds--;
    assert(!LuiFinishLaunchCapture(false)); // clock predates the start
    clockSeconds++;
    assert(LuiLaunchCaptureStatus() == Status::Off);
    assert(LuiLaunchCaptureArm(true) && LuiBeginLaunchCapture());
    waitForIdle();
    clockSeconds++; // moved backwards within interval while the process slept
    clockTicks += ghcapture::armLifetime * 1000;
    assert(!LuiFinishLaunchCapture(false)); // bounded even if wall time barely advanced
    // The transport re-checks after DNS/connection. Expiry while a send is
    // waiting discloses no bytes, even if the clock is adjusted back later.
    unsigned attempts;
    {
        const std::lock_guard lock(ghcollect::gate);
        attempts = ghcollect::begun;
        ghcollect::blockTransport = true;
    }
    const auto beforeDelayedSend = ghcollect::bodies.size();
    assert(LuiLaunchCaptureArm(true) && LuiBeginLaunchCapture());
    waitForAttempt(attempts + 1);
    clockSeconds += ghcapture::armLifetime;
    { const std::lock_guard lock(ghcollect::gate); ghcollect::blockTransport = false; }
    ghcollect::ready.notify_all();
    waitForIdle();
    assert(ghcollect::bodies.size() == beforeDelayedSend && LuiLaunchCaptureStatus() == Status::Off);
    assert(!LuiFinishLaunchCapture(false));

    // A carried-over manual marker becomes redundant on automatic coverage.
    assert(LuiLaunchCaptureArm(true) && marker);
    g_luiCrashConsent = 31;
    assert(LuiResetCaptureForPreference(true) && !marker);
    assert(!LuiLaunchCaptureArm(true) && !marker);
    assert(!LuiBeginLaunchCapture()); // background, no preflight or manual grant
    waitForIdle();
    assert(LuiLaunchCaptureStatus() == Status::Confirmed);
    const auto autoKey = g_luiCaptureRun->key;
    assert(g_luiCaptureRun->automaticConsent == 31);
    LuiCapturePhase(Phase::FramePresented, Architecture::X64);
    waitForIdle();
    assert(!LuiFinishLaunchCapture(false)); // observed failure uses its ordinary automatic report
    waitForIdle();
    assert(ghcollect::bodies.back() == ghcapture::ToJson(autoKey, 0, ghsession::Title::Other, {{}, {}, true}));

    // A completed healthy launch also closes. Every new launch gets a new capability.
    assert(!LuiBeginLaunchCapture());
    waitForIdle();
    assert(g_luiCaptureRun->key != autoKey && !LuiFinishLaunchCapture(true));
    waitForIdle();
    assert(LuiLaunchCaptureStatus() == Status::Off);

    // An offline send loses authority immediately when auto is disabled. Enabling
    // again with a new grant cannot authorize the old in-flight checkpoint.
    { const std::lock_guard lock(ghcollect::gate); attempts = ghcollect::begun; ghcollect::blockTransport = true; }
    const auto beforeOff = ghcollect::bodies.size();
    assert(!LuiBeginLaunchCapture());
    waitForAttempt(attempts + 1);
    g_luiCrashConsent = 0;
    assert(LuiResetCaptureForPreference(false));
    g_luiCrashConsent = 44;
    { const std::lock_guard lock(ghcollect::gate); ghcollect::blockTransport = false; }
    ghcollect::ready.notify_all();
    waitForIdle();
    assert(ghcollect::bodies.size() == beforeOff + 1 && ghcollect::bodies.back().find(R"("event":"close")") != std::string::npos);

    // Simulated process loss: a previous run cannot be reused or manually armed
    // at activation. The inbox retains its last known stage until its existing TTL.
    assert(!LuiBeginLaunchCapture());
    waitForIdle();
    const auto interrupted = g_luiCaptureRun->key;
    { const std::lock_guard lock(g_luiCaptureMutex); g_luiCaptureRun.reset(); }
    marker = std::string(ghcapture::armPrefix) + std::to_string(clockSeconds.load()) + "\n";
    LuiLoadLaunchCapture();
    assert(!marker && LuiLaunchCaptureStatus() == Status::Off);
    assert(!LuiBeginLaunchCapture());
    waitForIdle();
    assert(g_luiCaptureRun->key != interrupted);
    clockSeconds += ghcapture::armLifetime;
    const auto beforeStale = ghcollect::bodies.size();
    LuiCapturePhase(Phase::FramePresented, Architecture::X64);
    assert(!LuiFinishLaunchCapture(false) && ghcollect::bodies.size() == beforeStale);
    g_luiCrashConsent = 0;
    assert(LuiResetCaptureForPreference(false));
    waitForIdle();
    assert(!LuiBeginLaunchCapture() && LuiLaunchCaptureArm(true));
    std::cout << "Automatic and one-shot consent, phase coalescing, real receipt status, retry, close and expiry passed\n";
}
