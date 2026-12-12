// Windows file and WIC paths used by the Xbox launcher, with synthetic media.
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <filesystem>
#include <iostream>
#include "gh_art.h"

static std::atomic<bool> transferActive{false};

// A Home frame can show Last played and five different pins. Replaying the
// actual UI upload path catches cache churn that a single screenshot misses.
static void TestHomeArt(const std::string& image)
{
    GhCom<ID2D1Factory> factory;
    GhCom<IWICImagingFactory> wic;
    GhCom<IWICBitmap> surface;
    GhCom<ID2D1RenderTarget> target;
    assert(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.put())));
    assert(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(wic.put()))));
    assert(SUCCEEDED(wic->CreateBitmap(32,32,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,surface.put())));
    const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f);
    assert(SUCCEEDED(factory->CreateWicBitmapRenderTarget(surface.get(),props,target.put())));
    g_ghUi.dc = target.get();
    auto& ctx = ghart::g_art;
    ctx.running = true; // single-threaded, service the real disk queue between frames
    const std::vector<uint32_t> games{400,10,11,12,13,14,15,16,17,18,19};
    ghart::Allow(games,{});
    for (auto app : games) for (int kind : {GH_ART_COVER,GH_ART_HERO})
        assert(ghrepo::WriteFileAtomic(ghart::CachePath(app,kind),image));

    auto watch = [&](std::vector<uint32_t> visible) {
        int misses = 0, reloads = 0;
        for (int frame = 0; frame < 310; ++frame) {
            ghart::BeginFrame();
            for (auto app : visible) for (int kind : {GH_ART_HERO,GH_ART_COVER}) {
                auto* bitmap = ghart::Provide(nullptr,app,kind);
                if (frame >= 10 && !bitmap) ++misses;
            }
            if (frame >= 10) reloads += int(ctx.queue.size());
            while (!ctx.queue.empty()) {
                auto request = ctx.queue.front();
                ctx.queue.pop_front();
                ghart::LoadLocal(request,true);
            }
            int live = 0;
            for (const auto& item : ctx.items)
                if (item.kind == GH_ART_HERO && item.bmp) ++live;
            assert(live <= ghart::kMaxHeroes && ctx.fetch.empty());
        }
        std::cout << "Home: " << misses << " misses, " << reloads << " repeated loads in 300 frames" << std::endl;
        assert(misses == 0 && reloads == 0);
    };
    watch({400,400,10,11,12,13});  // Quick Play repeats Last played
    watch({400,10,11,12,13,14});   // a full page of unrelated pins
    watch({400,15,16,17,18,19});   // replace the row
    watch({400,10,11,12,13,14});   // return from a second page
    // A response from the previous page arrives after the current one filled.
    auto* stale = ghart::Find(19,GH_ART_HERO);
    assert(stale->state == ghart::kUnknown);
    stale->state = ghart::kQueued;
    ghart::LoadLocal({19,GH_ART_HERO},true);
    ghart::BeginFrame();
    for (uint32_t id : {400u,10u,11u,12u,13u,14u})
        assert(ghart::Provide(nullptr,id,GH_ART_HERO));
    assert(ctx.queue.empty());
    ghart::Allow({},{});
    assert(!ghart::Provide(nullptr,400,GH_ART_HERO));
    assert(!ghart::Find(400,GH_ART_COVER)->bmp && !ghart::Find(400,GH_ART_HERO)->bmp);
    ctx.running = false;
    g_ghUi.dc = nullptr;
}

int main()
{
    const auto hr = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    assert(SUCCEEDED(hr));
    const auto dir = std::filesystem::temp_directory_path() / (L"nexia-art-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(dir / "legacy");
    auto& ctx = ghart::g_art;
    ctx.dir = dir.wstring() + L"\\";
    ctx.alternate = (dir / "legacy").wstring() + L"\\";
    // A handmade 2 x 2 uncompressed 24-bit BMP. WIC identifies the content
    // the same way it identifies JPEG and PNG data in the deployed cache.
    std::string bitmap(70,0);
    bitmap[0]='B'; bitmap[1]='M'; bitmap[2]=70; bitmap[10]=54; bitmap[14]=40;
    bitmap[18]=2; bitmap[22]=2; bitmap[26]=1; bitmap[28]=24;
    bitmap[54]=0x60; bitmap[55]=0x40; bitmap[56]=0x20;
    TestHomeArt(bitmap);
    ghart::Allow({42},{70});
    auto reset = [](uint32_t app,int kind) {
        auto* it = ghart::Find(app,kind);
        if (!it) { ghart::g_art.items.emplace_back(); it = &ghart::g_art.items.back(); }
        it->app = app; it->kind = kind; it->state = ghart::kQueued; it->retryAt = 0; it->px.clear();
    };
    auto verify = [](uint32_t app,int kind) {
        const auto* item = ghart::Find(app,kind);
        assert(item && item->state == ghart::kPixels && item->w == 2 && item->h == 2 && item->px.size() == 16);
    };
    const auto legacy = ctx.alternate + L"70.cover.jpg";
    assert(ghrepo::WriteFileAtomic(legacy, bitmap));
    reset(70,GH_ART_COVER);
    ctx.retryNetworkAt = UINT64_MAX; // Simulate an unreachable Steam session.
    ghart::LoadLocal({70,GH_ART_COVER},true);
    verify(70,GH_ART_COVER);
    assert(ctx.fetch.empty());
    ctx.retryNetworkAt = 0;
    auto fresh = [&](uint32_t,int,std::vector<uint8_t>& b,bool&,std::string&) {
        b.assign(bitmap.begin(),bitmap.end()); return true;
    };
    ghart::SetCatalog({{101,""},{0,""}});
    assert(ghart::Allowed({101,GH_ART_STORE}) && !ghart::Allowed(101) && !ghart::Readable(101));
    assert(!ghart::Allowed({101,GH_ART_COVER}) && !ghart::Allowed({70,GH_ART_STORE}));
    reset(101,GH_ART_STORE);
    ghart::LoadLocal({101,GH_ART_STORE},true);
    assert(ctx.fetch.size()==1 && ctx.fetch.front()==ghart::Asset(101,GH_ART_STORE));
    assert(ghart::FetchOne({101,GH_ART_STORE},true,fresh)==ghart::SaveResult::Fetched);
    verify(101,GH_ART_STORE);
    for (int kind : {GH_ART_COVER,GH_ART_HERO}) {
        assert(GetFileAttributesW(ghart::CachePath(101,kind).c_str()) == INVALID_FILE_ATTRIBUTES);
        assert(GetFileAttributesW((ctx.dir+ghart::LocalName(101,kind,true)).c_str()) == INVALID_FILE_ATTRIBUTES);
    }
    reset(101,GH_ART_STORE);
    auto absent = [](uint32_t,int,std::vector<uint8_t>&,bool& gone,std::string&) { gone=true; return false; };
    ghart::FetchOne({101,GH_ART_STORE},true,absent);
    assert(ghart::Find(101,GH_ART_STORE)->state==ghart::kAbsent && !ghart::Find(101,GH_ART_STORE)->retryAt);
    reset(101,GH_ART_STORE);
    auto transient = [](uint32_t,int,std::vector<uint8_t>&,bool&,std::string&) { return false; };
    ghart::FetchOne({101,GH_ART_STORE},true,transient);
    assert(ghart::Find(101,GH_ART_STORE)->retryAt);
    reset(101,GH_ART_STORE);
    auto leaveStore = [&](uint32_t app,int kind,std::vector<uint8_t>& b,bool& missing,std::string& why) {
        ghart::SetCatalog({});
        return fresh(app,kind,b,missing,why);
    };
    assert(ghart::FetchOne({101,GH_ART_STORE},true,leaveStore)==ghart::SaveResult::AlreadyLocal);
    assert(!ghart::Find(101,GH_ART_STORE) && ctx.fetch.empty());
    assert(ghart::Allowed(42) && !ghart::Allowed(101));
    const auto hero = ghart::CachePath(42,GH_ART_HERO);
    reset(42,GH_ART_HERO);
    ghart::FetchOne({42,GH_ART_HERO},true,fresh);
    verify(42,GH_ART_HERO);
    ghart::SetCatalog({{42,""}});
    reset(42,GH_ART_STORE);
    ghart::LoadLocal({42,GH_ART_STORE},true);
    verify(42,GH_ART_STORE);
    assert(ctx.fetch.empty());
    ghart::SetCatalog({});
    reset(42,GH_ART_HERO);
    auto invalid = [](uint32_t,int,std::vector<uint8_t>& b,bool&,std::string&) {
        b.assign(100,0x5a); return true;
    };
    ghart::FetchOne({42,GH_ART_HERO},true,invalid);
    assert(ghart::Find(42,GH_ART_HERO)->retryAt);
    std::vector<uint8_t> bytes;
    assert(ghrepo::ReadFileAll(hero,bytes,1024) && std::string(bytes.begin(),bytes.end()) == bitmap);
    // A second session can read the banner even when the CDN cannot reply.
    reset(42,GH_ART_HERO);
    ghart::LoadLocal({42,GH_ART_HERO},true);
    verify(42,GH_ART_HERO);
    // A locked cache entry can still be drawn from a freshly decoded response;
    // the old file remains intact.
    HANDLE held = CreateFileW(hero.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    assert(held != INVALID_HANDLE_VALUE);
    bitmap[54] = 0x40;
    reset(42,GH_ART_HERO);
    ghart::FetchOne({42,GH_ART_HERO},true,fresh);
    verify(42,GH_ART_HERO);
    CloseHandle(held);
    assert(ghrepo::ReadFileAll(hero,bytes,1024) && bytes[54] == 0x60);
    ghart::Allow({99},{70});
    assert(ghart::Find(42,GH_ART_HERO)->px.empty() && !ghart::Readable(42) && ghart::Readable(70));
    // Writes pause before using the volume reserve. Keep the existing game,
    // retain the new page for retry, and skip HTTP when no write can fit.
    ctx.reserve = UINT64_MAX;
    int requests = 0;
    auto counted = [&](uint32_t app,int kind,std::vector<uint8_t>& b,bool& absent,std::string& why) {
        ++requests;
        return fresh(app,kind,b,absent,why);
    };
    assert(ghart::FetchOne({99,GH_ART_HERO},false,counted) == ghart::SaveResult::Storage);
    assert(requests == 0 && GetFileAttributesW(hero.c_str()) != INVALID_FILE_ATTRIBUTES);
    assert(GetFileAttributesW(ghart::CachePath(99,GH_ART_HERO).c_str()) == INVALID_FILE_ATTRIBUTES);
    ctx.reserve = 1;
    assert(ghart::FetchOne({70,GH_ART_COVER},false,counted) == ghart::SaveResult::AlreadyLocal);
    assert(requests == 0); // A legacy file on the alternate drive is already available offline.
    assert(ghart::FetchOne({99,GH_ART_HERO},false,counted) == ghart::SaveResult::Fetched);
    assert(requests == 1 && GetFileAttributesW(ghart::CachePath(99,GH_ART_HERO).c_str()) != INVALID_FILE_ATTRIBUTES);

    // Different free-space floors emulate a development volume at its reserve
    // and an independent LocalState with room. New pages use the second path.
    ghart::Allow({99,100,101},{70});
    ctx.reserve = UINT64_MAX;
    ctx.alternateReserve = 1;
    assert(ghart::FetchOne({100,GH_ART_COVER},false,counted) == ghart::SaveResult::Fetched);
    auto fallback = ctx.alternate + ghart::LocalName(100,GH_ART_COVER);
    assert(ghrepo::ReadFileAll(fallback,bytes,1024) && std::string(bytes.begin(),bytes.end()) == bitmap);
    assert(GetFileAttributesW(ghart::CachePath(100,GH_ART_COVER).c_str()) == INVALID_FILE_ATTRIBUTES);
    reset(100,GH_ART_COVER);
    ghart::LoadLocal({100,GH_ART_COVER},true);
    verify(100,GH_ART_COVER);

    // An atomic rename can fail after a successful free-space check. An
    // unrelated directory at the intended destination forces that case.
    ctx.reserve = 1;
    const auto lockedDestination = ghart::CachePath(101,GH_ART_HERO);
    assert(CreateDirectoryW(lockedDestination.c_str(),nullptr));
    assert(ghart::FetchOne({101,GH_ART_HERO},false,counted) == ghart::SaveResult::Fetched);
    assert(ghrepo::ReadFileAll(ctx.alternate + ghart::LocalName(101,GH_ART_HERO),bytes,1024));
    assert(std::string(bytes.begin(),bytes.end()) == bitmap);
    assert(RemoveDirectoryW(lockedDestination.c_str()));
    ctx.alternateReserve = 0;

    // Exercise the actual background worker without any on-screen requests.
    // A transient failure gets another turn after the other games have saved.
    ghart::Allow({700,701},{});
    ctx.running = true;
    ctx.transfersActive = +[] { return transferActive.load(); };
    transferActive = true;
    ghart::Prefetch({700,701});
    std::atomic<int> firstAttempts{0};
    auto background = [&](uint32_t app,int kind,std::vector<uint8_t>& b,bool& absent,std::string& why) {
        if (app == 700 && kind == GH_ART_COVER && ++firstAttempts == 1) {
            why = "HTTP 404 synthetic"; // unresolved store record, retry this asset
            return false;
        }
        return fresh(app,kind,b,absent,why);
    };
    std::thread network([&] {
        const auto workerHr = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        assert(SUCCEEDED(workerHr));
        ghart::RunNetwork(background);
        CoUninitialize();
    });
    auto wait = [](auto ready) {
        const auto stopAt = GetTickCount64()+10000;
        while (!ready()) { assert(GetTickCount64()<stopAt); Sleep(10); }
    };
    wait([&] {
        std::lock_guard lock(ctx.mu);
        return ctx.prefetch.size()==4 && ctx.nextBackgroundAt > GetTickCount64();
    });
    assert(firstAttempts==0 && GetFileAttributesW(ghart::CachePath(701,GH_ART_HERO).c_str()) == INVALID_FILE_ATTRIBUTES);
    transferActive = false; // scheduler resumes from the first title without reopening a page
    wait([&] {
        std::lock_guard lock(ctx.mu);
        return ctx.prefetch.size()==1 && ctx.prefetch.front().readyAt &&
               GetFileAttributesW(ghart::CachePath(701,GH_ART_HERO).c_str()) != INVALID_FILE_ATTRIBUTES;
    });
    {
        std::lock_guard lock(ctx.mu);
        assert(ctx.prefetch.front().asset == ghart::Asset(700,GH_ART_COVER) && firstAttempts==1);
        ctx.prefetch.front().readyAt = 0; // advance the retry deadline
    }
    ctx.fetchCv.notify_one();
    wait([&] { return GetFileAttributesW(ghart::CachePath(700,GH_ART_COVER).c_str()) != INVALID_FILE_ATTRIBUTES; });
    for (uint32_t app : {700u,701u}) for (int kind : {GH_ART_COVER,GH_ART_HERO}) {
        assert(ghrepo::ReadFileAll(ghart::CachePath(app,kind),bytes,1024) && std::string(bytes.begin(),bytes.end())==bitmap);
    }
    assert(firstAttempts==2);
    // A game transfer started while the HTTP call was in flight. Do not write
    // art at the expense of the disk reservation already given to the game.
    ghart::Allow({600,700,701},{});
    auto startsTransfer = [&](uint32_t app,int kind,std::vector<uint8_t>& b,bool& absent,std::string& why) {
        transferActive = true;
        return fresh(app,kind,b,absent,why);
    };
    assert(ghart::FetchOne({600,GH_ART_COVER},false,startsTransfer) == ghart::SaveResult::TransferActive);
    assert(GetFileAttributesW(ghart::CachePath(600,GH_ART_COVER).c_str()) == INVALID_FILE_ATTRIBUTES);
    transferActive = false;
    { std::lock_guard lock(ctx.mu); ctx.stop = true; }
    ctx.fetchCv.notify_one();
    network.join();
    ctx.running = false;
    // These two directories share a real volume. The lower floor of the
    // alternate must never let writes consume the primary reserve.
    assert(ghart::Init(ctx.dir,ctx.alternate,UINT64_MAX,nullptr,nullptr,1));
    assert(ctx.sharedReserve.load() == UINT64_MAX);
    assert(!ghart::HasTravelSpace(ctx.alternate,ctx.alternateReserve,70));
    ghart::Shutdown();
    // Both idle workers must observe an immediate shutdown after startup.
    for (int i=0; i<8; ++i) {
        assert(ghart::Init(ctx.dir,ctx.alternate,6ull << 20,nullptr));
        ghart::Shutdown();
    }
    assert(ghart::Init(ctx.dir,ctx.alternate,0,nullptr));
    ghart::Allow({42},{});
    reset(42,GH_ART_HERO);
    ghart::LoadLocal({42,GH_ART_HERO},true);
    verify(42,GH_ART_HERO);
    ghart::Prefetch({42});
    { std::lock_guard lock(ctx.mu); assert(ctx.prefetch.empty()); }
    ghart::Shutdown();
    assert(GetFileAttributesW(hero.c_str()) != INVALID_FILE_ATTRIBUTES);
    std::filesystem::remove_all(dir);
    CoUninitialize();
    std::cout << "Offline WIC cache reads, legacy location, fallback scope, atomic writes and full-library travel archiving passed\n";
}
