// Windows file and WIC paths used by the Xbox launcher, with synthetic media.
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <filesystem>
#include <iostream>
#include "gh_art.h"

int main()
{
    const auto hr = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    assert(SUCCEEDED(hr));
    const auto dir = std::filesystem::temp_directory_path() / (L"nexia-art-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(dir / "legacy");
    auto& ctx = ghart::g_art;
    ctx.dir = dir.wstring() + L"\\";
    ctx.alternate = (dir / "legacy").wstring() + L"\\";
    ghart::Allow({42},{70});
    // A handmade 2 x 2 uncompressed 24-bit BMP. WIC identifies the content
    // the same way it identifies JPEG and PNG data in the deployed cache.
    std::string bitmap(70,0);
    bitmap[0]='B'; bitmap[1]='M'; bitmap[2]=70; bitmap[10]=54; bitmap[14]=40;
    bitmap[18]=2; bitmap[22]=2; bitmap[26]=1; bitmap[28]=24;
    bitmap[54]=0x60; bitmap[55]=0x40; bitmap[56]=0x20;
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
    const auto hero = ghart::CachePath(42,GH_ART_HERO);
    reset(42,GH_ART_HERO);
    ghart::FetchOne({42,GH_ART_HERO},true,fresh);
    verify(42,GH_ART_HERO);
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
    // A speculative fetch cannot make room by deleting a previously saved file.
    ctx.diskCap = 72;
    ghart::FetchOne({99,GH_ART_HERO},false,fresh);
    assert(GetFileAttributesW(hero.c_str()) != INVALID_FILE_ATTRIBUTES);
    assert(GetFileAttributesW(ghart::CachePath(99,GH_ART_HERO).c_str()) == INVALID_FILE_ATTRIBUTES);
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
    std::cout << "Offline WIC cache reads, legacy location, fallback scope, atomic writes and budget passed\n";
}
