#include "gh_gameplay_delivery.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
using namespace ghgame;
using Title = ghsession::Title;
constexpr uint64_t build = 0x000000010002006dULL, consent = 100*ghcollect::kFileTimeTicksPerSecond;
constexpr auto id = "00000000-0000-4000-8000-000000000001";

// Exercise the real delivery/monitor adapter using only an in-memory filesystem
// and an explicitly controlled transport. Never contact a real inbox.
static std::atomic<uint64_t> clockMs{1000}, g_luiCrashConsent{consent};
static Signals g_gameSignals;
static std::atomic<unsigned> g_gmodMenuProgress{};
static unsigned GhGmodMultiplayerProgress() noexcept {return 0;}
static ghsequence::Observer g_liveSequence;
static std::mutex g_padMutex;
static bool g_padConnected = true;
static uint64_t GetTickCount64() { return clockMs; }
static uint64_t GhOwnPackageVersion() { return build; }
static bool LuiCrashCollectionAllowed(uint64_t c) { return c && c==g_luiCrashConsent; }
static uint64_t LuiCrashNowSeconds() { return 200; }
static std::string LuiNewCrashId() { return id; }
static std::string saved;
constexpr auto kLocalState = L"";
static bool DeleteFileW(const wchar_t*) { saved.clear(); return true; }
static int GetLastError() { return 0; }
constexpr int ERROR_FILE_NOT_FOUND = 2;
namespace ghrepo {
bool WriteFileAtomic(const std::wstring&,const std::string& s) { saved=s; return true; }
bool ReadFileAll(const std::wstring&,std::vector<uint8_t>& b,size_t) {
    b.assign(saved.begin(),saved.end()); return !b.empty();
}
}
namespace ghcollect {
inline constexpr struct { const char* path; } kEndpoint{"test"};
struct HttpResponse {unsigned status{}; std::string receipt;};
std::atomic<int> calls{};
std::atomic<bool> online{};
template<class F> HttpResponse PostPrivate(const char*,const std::string& body,const std::string& uuid,F allow,uint64_t key){
    assert(allow(key) && body.size() < kMaxBody && uuid == id);
    ++calls;
    return online ? HttpResponse{201,uuid} : HttpResponse{503,{}};
}
}
#include "gh_gameplay_io.h"

static auto Bytes(const std::string& data) {
    return std::span(reinterpret_cast<const uint8_t*>(data.data()),data.size());
}
template<class F> void Until(F check) {
    for(int i=0;i<500;++i){
        { std::lock_guard l(Sender().mutex); if(check()) return; }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(false);
}
int main() {
    using namespace ghsequence;
    Signals s;
    s.Present(777); assert(!s.frames);
    s.Begin(); s.glMode=1920|0xc000u; s.glInput=0x1000u;
    assert(s.GlDetails()==(1920|0xd000u));
    s.glInput.fetch_or(0x2000u); assert(s.GlDetails()==(1920|0xf000u));
    s.glInput.fetch_or(3u); assert(s.GlDetails()==(1920|0xf003u));
    s.Begin(); assert(!s.GlDetails());
    s.Begin(); s.Pause(1,true); s.Pause(4,true); s.Pause(1,false);
    assert(s.paused==4); s.Pause(4,false);
    Sampler hl(Title::HalfLife,build,1000);
    Observer observer; observer.Begin(true);
    observer.Open(L"private-folder/maps/c0a0e.bsp",true,false);
    observer.Open(L"private-folder/maps/graphs/c0a0e.nod",false,true);
    std::vector<Report> reports;
    for(uint64_t t=1500;t<=91000;t+=500) {
        for(int f=29;f>=0;--f) s.Present(t-16*f);
        if(t==16500) observer.Open(L"other-path/maps/graphs/c0a0e.nod",true,false);
        auto o=s.Read(); o.evidence=observer.Snapshot(); o.pad=Pad::Connected; o.details=observer.Details();
        if(auto r=hl.Tick(t,o,false)) reports.push_back(*r);
    }
    assert(reports.size()==4 && reports[0].reason==Kind::Map && reports[0].evidence.graph==Graph::Missing);
    assert((reports[0].details & 1024) && reports[0].Json().find("details")!=std::string::npos);
    assert(reports[1].reason==Kind::Map && reports[1].evidence.graph==Graph::Opened);
    assert(reports[2].elapsedSec==30 && reports[3].elapsedSec==90 && reports[3].frames==3600);
    for(const auto& r:reports) {
        assert(r.spanMs*60==r.frames*1000 && r.presentation==Present::Recent);
        assert(r.Json().find("private")==std::string::npos && r.Json().size()<ghcollect::kMaxBody);
        std::cout<<r.Json()<<'\n';
    }
    assert(GmodDetails(20475,0)==20475);
    assert(GmodDetails(20475,1|8|32)==(0xa000u|1|8|32));
    assert(GmodDetails(8192,16)==(0xc000u|16));
    Sampler display(Title::GeometryDash,build,1000);
    for (uint64_t t=1500;t<=86000;t+=500) {
        Observation o{}; o.frames=t; o.last=t; o.details=480 | (t<=11000 ? 0x2000u : 0xe000u);
        auto note=display.Tick(t,o,false);
        assert(bool(note)==(t==11000 || t==26000 || t==86000));
        if (note) assert(note->details==o.details && note->reason==Kind::Sample);
    }
    Sampler browser(Title::GarrysMod,build,1000);
    for (uint64_t t=1500;t<=6000;t+=500) {
        Observation o{}; o.frames=t; o.last=t; o.details=GmodDetails(20475,t<3000?1:41);
        auto note=browser.Tick(t,o,false);
        assert(bool(note)==(t==4000));
        if (note) assert(note->details==0xa029 && note->reason==Kind::Sample);
    }
    Sampler game(Title::GarrysMod,build,1000);
    s.Begin(); s.Present(1500);
    unsigned step=0;
    for(uint64_t t=1500;t<=92000;t+=500) {
        auto o=s.Read(); o.evidence=observer.Snapshot();
        o.details=65535;
        if(auto r=game.Tick(t,o,false)){
            assert(r->details==65535);
            assert(r->evidence.map==Map::Unseen);
            if(r->reason==Kind::FrameGap){
                constexpr uint64_t expected[]={3000,10000,30000,90000};
                assert(step<4 && r->gapMs==expected[step++]);
            }
            std::cout<<r->Json()<<'\n';
        }
    }
    assert(step==4);
    s.Present(92500);
    auto resumed=game.Tick(92500,s.Read(),false);
    assert(resumed && resumed->reason==Kind::Recovery && resumed->gapMs==0 && resumed->maxGapMs==91000);
    std::cout<<resumed->Json()<<'\n';
    for(uint64_t t=93000;t<=120000;t+=500) assert(!game.Tick(t,s.Read(),true));
    assert(!game.Tick(120500,s.Read(),false));
    assert(!game.Tick(125000,s.Read(),false)); // scheduler gap
    assert(!game.Tick(125500,s.Read(),false));
    Sampler startup(Title::GeometryDash,build,1000);
    s.Begin(); s.Advance(Stage::Context); s.Advance(Stage::Window);
    for(uint64_t t=1500;t<=10500;t+=500) assert(!startup.Tick(t,s.Read(),false));
    auto wait=startup.Tick(11000,s.Read(),false);
    assert(wait && wait->reason==Kind::StartupWait && wait->stage==Stage::Context && wait->frames==0);
    std::cout<<wait->Json()<<'\n';
    assert(startup.Tick(11500,s.Read(),false,true)->reason==Kind::End);
    Outbox q,restored;
    for(unsigned i=0;i<20;i++) q.Add({id,consent,100+i,*wait});
    const auto encoded=q.Encode();
    assert(encoded.size()==Outbox::maxBytes);
    restored.Restore(Bytes(encoded),consent,200);
    assert(restored.Oldest().at==108 && restored.Oldest().report.Json()==wait->Json());
    restored.Restore(Bytes(encoded),consent+1,200); assert(restored.Empty());
    restored.Restore(Bytes(encoded),consent,259320); assert(restored.Empty());
    restored.Restore(Bytes(encoded).subspan(1),consent,200); assert(restored.Empty());
    auto corrupt=encoded; corrupt[3]^=1;
    restored.Restore(Bytes(corrupt),consent,200); assert(restored.Oldest().at==109);
    assert(wait->Json().find("details")==std::string::npos);
    auto scaled=*wait; scaled.details=0x1000u | 480;
    q.Add({id,consent,201,scaled});
    restored.Restore(Bytes(q.Encode()),consent,202);
    for(unsigned i=1;i<Outbox::capacity;i++) restored.Remove(id);
    assert(!restored.Empty() && restored.Oldest().report.Json()==scaled.Json());
    std::cout<<scaled.Json()<<'\n';
    s.glMode=8192; s.Begin(); assert(!s.glMode);
    Monitor monitor;
    g_luiCrashConsent=0; monitor.Start(70,1000); assert(!g_gameSignals.enabled); monitor.Finish();
    g_luiCrashConsent=consent;
    monitor.Start(322170,1000);
    g_gameSignals.Advance(Stage::Context); clockMs=1500;
    monitor.Finish();
    Until([]{return ghcollect::calls==1 && !saved.empty();});
    auto original=saved;
    g_luiCrashConsent=0; assert(Sender().Revoke());
    Until([]{return !Sender().worker;});
    assert(saved.empty() && ghcollect::calls==1);
    saved=original; ghcollect::online=true; g_luiCrashConsent=consent;
    Sender().Restore();
    Until([]{return !Sender().worker;});
    assert(saved.empty() && ghcollect::calls==2);
    std::cout<<"Gameplay cadence, tram graphs, startup, pause, gap recovery, opt-out and offline restore passed\n";
}
