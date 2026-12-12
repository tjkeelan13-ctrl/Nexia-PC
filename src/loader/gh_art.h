// Public Steam artwork saved on the console for offline game pages.
//
// Download public Steam assets on the console for a current library row or a
// managed installation with an on-disk Steam ID and an executable. No account
// or personal information is sent to the CDN. Art is never packaged with the app.
// Store catalog cards share the workers and keep their own transient media scope.
// Disk reads and WIC decoding continue while a separate worker waits on HTTPS.
//
// A std::thread in a packaged app comes up MTA (see the UCRT/_beginthreadex
// note in the project log), which is what makes WIC usable off the UI thread at
// all. D2D bitmaps are NOT made here: a bitmap belongs to the device that made
// it, so the last hop stays on the thread that owns the render target, and it
// is rate-limited (kDecodePerFrame) so a freshly-scrolled wall costs a few
// milliseconds a frame instead of one long stall.
//
// Save on the development volume first. LocalState shares a small console
// volume with saves and diagnostics. Keep space available in both locations
// and retry new writes when there is room. Previously saved images stay on disk.
//
// Beside the games' tree, never inside it: `D:\DevelopmentFiles\gh_games` is
// mapped into the guest's VFS, and this is ours, not the game's.
//
// In memory there is a second, separate cap: decoded bitmaps are video memory,
// and dropping the least recently drawn is what keeps a long browse flat.
#pragma once

#include <wincodec.h>
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "gh_art_cache.h"
#include "gh_console_home.h"
#include "gh_repo.h"   // ghrepo::HttpGet / ReadFileAll / Widen -- the loader's own WinHTTP path
#include "gh_ui.h"     // GhCom, g_ghUi, GH_ART_COVER / GH_ART_HERO

namespace ghart {

// Steam's store art lives at TWO path shapes, and a console needs both.
//
// The old one is flat and guessable: /steam/apps/<appid>/library_600x900.jpg.
// It still answers 200 for most of a library and costs nothing to try, so it
// is still what we ask for first.
//
// The new one is not guessable at all. Steam now files each asset under a
// per-asset content hash --
//   store_item_assets/steam/apps/<appid>/<40 hex>/library_capsule.jpg
// -- and the filename moved too: `library_capsule.jpg` for most recent items,
// still `library_600x900.jpg` for some, and `portrait.png` for a handful of
// older republished ones. Measured on this library, 2026-11-10: 134 of 156
// owned titles answer on the flat path and 22 only exist behind a hash, which
// is why Dead as Disco, Cheese Rolling, RV There Yet?, Scratch Creek, PEAK,
// Forza Horizon 6 and all three Disney Infinity Gold Editions came out as
// typographic plates. No amount of guessing finds a 40-hex directory, so for
// those we ASK: IStoreBrowseService/GetItems answers with `asset_url_format`
// (the path, hash included) and the real filename per asset.
//
// Note the host differs too. `shared.cloudflare.steamstatic.com` 301s to
// `shared.steamstatic.com`; we name the latter and save the hop.
constexpr const char* kHost      = "https://cdn.cloudflare.steamstatic.com/steam/apps/";
constexpr const char* kAssetHost = "https://shared.steamstatic.com/store_item_assets/";
constexpr const char* kStoreApi  =
    "https://api.steampowered.com/IStoreBrowseService/GetItems/v1/?input_json=";
// A GetItems reply for one title is a few KB. This is a ceiling, not a size.
constexpr uint64_t kMaxJsonBytes = 256ull * 1024;

// The two assets the Cabinet layout draws. `logo.png` is deliberately not here:
// the title screen sets the name in type over the hero, so a wordmark PNG would
// be a second download for a worse result on a television.
inline const char* AssetName(int kind)
{
    return kind == GH_ART_HERO ? "library_hero.jpg" : "library_600x900.jpg";
}

// What we decode to, NOT what Steam sends. A capsule is 600x900 and is drawn
// about 240 wide on the wall and 250 wide on the title screen; decoding it at
// 600 wide would cost 2.1 MB of video memory per title to throw five sixths of
// it away at draw time. The hero is 1920x620 and is drawn across the whole
// window, so it keeps most of its resolution.
constexpr int kCoverW = 360;
constexpr int kHeroW  = 1536;
constexpr int kCatalogW = 640;
constexpr size_t kCatalogRows = 64;
constexpr int kCatalogBitmaps = 12;
constexpr uint64_t kCatalogMaxBytes = 2ull << 20;

inline int TargetW(int kind){ return kind == GH_ART_STORE ? kCatalogW : kind == GH_ART_HERO ? kHeroW : kCoverW; }

// Keep space available for saves, diagnostics and other apps. GPU memory stays
// separately bounded: a decoded cover is 777 KiB and a hero is about 3 MiB.
constexpr uint64_t kTravelReserveDev   = 256ull << 20;
constexpr uint64_t kTravelReserveLocal =  64ull << 20;
constexpr int      kMaxCovers      = 44;
// Last played can be different from every game on the visible pins page.
// Evicting even one of these makes Home request it again every frame.
constexpr int      kMaxHeroes      = 1 + ghhome::CardsPerPage;
constexpr int      kDecodePerFrame = 2;      // D2D bitmaps created per frame
constexpr int      kQueueMax       = 48;
// How wide the warmed margin is lives with the seam, as kGhUiArtWarmRows in
// gh_ui.h: it is the layout that knows what a row is. What matters HERE is that
// it fits. The wall is 6 wide and 2 rows tall, so two rows of margin is 24
// covers warmed around 12 drawn -- 36 live, inside the 44 a cover cache holds,
// which is why kMaxCovers did not have to move. A third row would not fit.
//
// The warm lane's own bound. It is re-asked every frame for whatever is beside
// the viewport, so it only ever holds one viewport's worth plus whatever the
// last scroll position left behind.
constexpr int      kWarmMax         = 64;
// Bitmaps created per frame for covers that are NOT on screen yet. Separate
// from kDecodePerFrame on purpose: a wall that is busy drawing must not starve
// the warming that stops it being busy next time, and a wall that is idle
// (which is most frames while reading the shelf) gets through a row in six
// frames. Worst case the two budgets together are four uploads in a frame.
constexpr int      kPromotePerFrame = 2;
constexpr uint64_t kMaxFetchBytes  = 6ull * 1024 * 1024;   // a capsule is ~90 KB; a hero ~400 KB
// A title Steam has no asset for is remembered, so the console does not ask
// again every launch -- but not forever, because art does get added.
constexpr uint64_t kAbsentDays = 14;

enum State : uint8_t {
    kUnknown = 0,   // never asked for
    kQueued  = 1,   // the worker has it
    kPixels  = 2,   // decoded; waiting for a D2D bitmap on the UI thread
    kReady   = 3,   // `bmp` is drawable
    kAbsent  = 4    // Steam has no such asset, or the fetch failed for good
};

struct Item {
    uint32_t             app   = 0;
    int                  kind  = 0;
    uint8_t              state = kUnknown;
    GhCom<ID2D1Bitmap>   bmp;            // UI thread only
    std::vector<uint8_t> px;             // BGRA, worker -> UI thread
    uint32_t             w = 0, h = 0;
    uint64_t             retryAt = 0;    // nonzero only for a transient failure
    uint64_t             used = 0;       // frame number of the last draw (LRU)
};

using Asset = std::pair<uint32_t,int>;
struct TravelRequest { Asset asset; uint64_t readyAt = 0; };
struct Ctx {
    std::wstring dir, alternate;              // primary and fallback archives, both readable
    uint64_t     reserve = kTravelReserveLocal, alternateReserve = 0;
    // A volume may have more than one mount path. Keep the stricter reserve
    // for metadata and artwork alike when both paths draw on the same bytes.
    std::atomic<uint64_t> sharedReserve{0};
    void (*log)(const std::string&) = nullptr;
    std::atomic<bool(*)()> transfersActive{nullptr};

    std::mutex              mu;               // guards items, queue, allowed
    std::condition_variable cv;
    std::vector<Item>       items;
    std::deque<std::pair<uint32_t, int>> queue;
    // Covers just outside the viewport: fetched and decoded exactly like the
    // drawn ones, but drained only when `queue` is empty, so a tile the user is
    // looking at is never behind one they might scroll to. See Warm().
    std::deque<std::pair<uint32_t, int>> warm;
    LibraryAccess           access;
    // Only current Store results can request these transient landscape images.
    std::unordered_map<uint32_t,std::string> catalog;
    std::deque<std::pair<uint32_t,int>> fetch; // visible disk misses get network priority
    uint64_t retryNetworkAt = 0;
    std::condition_variable fetchCv;
    bool                    allowAll = false; // only the preview harness sets this
    // Covers and banners for eligible games that are not currently visible.
    // The network worker serves a visible disk miss before taking its next item.
    std::deque<TravelRequest> prefetch; // fresh work first, timed retries at the end
    uint64_t nextBackgroundAt = 0;
    uint64_t generation = 0;
    std::vector<uint32_t> previousOrder;

    std::thread      worker, network;
    std::atomic<bool> stop{false};
    std::atomic<bool> running{false};
    uint64_t         frame = 0;
    int              decodedThisFrame = 0;
    std::atomic<int> fetched{0}, missing{0}, failed{0};
    std::atomic<int> resolved{0};
    // FRAMES in which a cover was drawn as a typographic plate while its art
    // was still on its way -- one cover plated for ten frames counts ten. This
    // is the number the warming exists to hold still: it climbs once as a page
    // fills and must then stop, because a cover that is ready before it is on
    // screen never lands here. If it keeps climbing while someone scrolls, the
    // margin is too small or the worker is not keeping up.
    std::atomic<int> late{0};
    int              saidLate = -1;           // UI thread only
    uint64_t         saidLateFrame = 0;
};

inline Ctx g_art;

inline bool TransfersActive()
{
    auto active = g_art.transfersActive.load();
    return active && active();
}

inline void Log(const std::string& s){ if (g_art.log) g_art.log(s); }

// ---------------------------------------------------------------------------
// Paths
// ---------------------------------------------------------------------------
inline std::wstring LocalName(uint32_t app, int kind, bool absent = false)
{
    return std::to_wstring(app) + (kind == GH_ART_HERO ? L".hero" : L".cover") + (absent ? L".none" : L".jpg");
}
inline std::wstring CachePath(uint32_t app, int kind) { return g_art.dir + LocalName(app,kind); }

inline bool FileAgeDays(const std::wstring& p, uint64_t* days, uint64_t* modified = nullptr)
{
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fa)) return false;
    ULARGE_INTEGER t{}, now{};
    t.LowPart = fa.ftLastWriteTime.dwLowDateTime; t.HighPart = fa.ftLastWriteTime.dwHighDateTime;
    FILETIME nf{}; GetSystemTimeAsFileTime(&nf);
    now.LowPart = nf.dwLowDateTime; now.HighPart = nf.dwHighDateTime;
    const uint64_t d = (now.QuadPart > t.QuadPart) ? (now.QuadPart - t.QuadPart) : 0;
    if (modified) *modified = t.QuadPart;
    if (days) *days = d / (10000000ull * 60 * 60 * 24);
    return true;
}

// ---------------------------------------------------------------------------
// Check free space available to this app before publishing a new atomic file.
inline bool HasTravelSpace(const std::wstring& dir, uint64_t reserve, uint64_t incoming)
{
    if (!reserve) return false; // read-only location
    reserve = (std::max)(reserve,g_art.sharedReserve.load());
    ULARGE_INTEGER available{};
    return !dir.empty() && GetDiskFreeSpaceExW(dir.c_str(), &available, nullptr, nullptr) &&
           available.QuadPart >= reserve && incoming <= available.QuadPart - reserve;
}

inline bool CurrentAbsence(uint32_t app, int kind)
{
    const auto name = LocalName(app,kind,true);
    // Earlier builds recorded transient failures as missing. Trust a marker
    // only when its directory has been migrated, including on read-only roots.
    for (const auto* dir : {&g_art.dir,&g_art.alternate}) {
        uint64_t days = 0;
        if (!dir->empty() && FileAgeDays(*dir + name,&days) && days < kAbsentDays &&
            GetFileAttributesW((*dir + L"absence.rule3").c_str()) != INVALID_FILE_ATTRIBUTES)
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Decode (worker thread)
// ---------------------------------------------------------------------------
// JPEG bytes -> 32-bit BGRA, scaled to the width the UI actually draws at.
// Scaled in WIC rather than at draw time for the reason in the kCoverW note,
// and converted here rather than on the UI thread because this is the
// expensive half.
inline bool DecodeToPixels(const std::vector<uint8_t>& jpeg, int targetW,
                           std::vector<uint8_t>& out, uint32_t& ow, uint32_t& oh, uint64_t maxPixels = UINT64_MAX,
                           bool landscape = false)
{
    out.clear(); ow = oh = 0;
    if (jpeg.size() < 64) return false;

    GhCom<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                __uuidof(IWICImagingFactory), (void**)wic.put())) || !wic)
        return false;

    GhCom<IWICStream> st;
    if (FAILED(wic->CreateStream(st.put())) || !st) return false;
    if (FAILED(st->InitializeFromMemory((BYTE*)jpeg.data(), (DWORD)jpeg.size()))) return false;

    GhCom<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromStream(st.get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                            dec.put())) || !dec)
        return false;
    GhCom<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, frame.put())) || !frame) return false;

    UINT sw = 0, sh = 0;
    if (FAILED(frame->GetSize(&sw, &sh)) || !sw || !sh || uint64_t(sw)*sh > maxPixels ||
        (landscape && sh > sw)) return false;

    // Scale first, convert second: scaling 8-bit YCbCr is cheaper than scaling
    // the 32-bit result, and WIC's scaler takes the decoder's own format.
    GhCom<IWICBitmapSource> src;
    src.p = (IWICBitmapSource*)frame.get(); src.p->AddRef();
    GhCom<IWICBitmapScaler> scaler;
    if ((int)sw > targetW && targetW > 0) {
        const UINT tw = (UINT)targetW;
        const UINT th = (UINT)((uint64_t)sh * tw / sw);
        if (th >= 1 && SUCCEEDED(wic->CreateBitmapScaler(scaler.put())) && scaler &&
            SUCCEEDED(scaler->Initialize(src.get(), tw, th, WICBitmapInterpolationModeFant))) {
            src.reset();
            src.p = (IWICBitmapSource*)scaler.get(); src.p->AddRef();
            sw = tw; sh = th;
        }
    }

    if (landscape && sw > UINT(targetW)) return false;  // keep the decoded tile bound if scaling failed
    GhCom<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(conv.put())) || !conv) return false;
    if (FAILED(conv->Initialize(src.get(), GUID_WICPixelFormat32bppPBGRA,
                                WICBitmapDitherTypeNone, nullptr, 0.f,
                                WICBitmapPaletteTypeCustom)))
        return false;

    const size_t stride = (size_t)sw * 4;
    out.resize(stride * sh);
    if (FAILED(conv->CopyPixels(nullptr, (UINT)stride, (UINT)out.size(), out.data()))) {
        out.clear();
        return false;
    }
    ow = sw; oh = sh;
    return true;
}

// ---------------------------------------------------------------------------
// The worker
// ---------------------------------------------------------------------------
inline Item* Find(uint32_t app, int kind)        // caller holds the lock
{
    for (auto& it : g_art.items) if (it.app == app && it.kind == kind) return &it;
    return nullptr;
}

inline bool Allowed(uint32_t app)                // caller holds the lock
{
    return g_art.allowAll || g_art.access.Fetch(app);
}

inline bool Readable(uint32_t app)                 // caller holds the lock
{
    return Allowed(app);
}

inline bool Allowed(Asset asset)                 // caller holds the lock
{
    return asset.second == GH_ART_STORE ? g_art.catalog.contains(asset.first) : Allowed(asset.first);
}

inline void SetCatalog(const std::vector<std::pair<uint32_t,std::string>>& rows)
{
    std::unordered_map<uint32_t,std::string> next;
    for (const auto& [app,url] : rows) {
        if (next.size() == kCatalogRows) break;
        if (app) next.try_emplace(app,CatalogImageUrl(app,url));
    }
    std::lock_guard lock(g_art.mu);
    auto stale = [&](uint32_t app, int kind) {
        if (kind != GH_ART_STORE) return false;
        const auto newUrl = next.find(app);
        const auto oldUrl = g_art.catalog.find(app);
        return newUrl == next.end() || oldUrl == g_art.catalog.end() || newUrl->second != oldUrl->second;
    };
    std::erase_if(g_art.items,[&](const Item& it){ return stale(it.app,it.kind); });
    for (auto* queue : {&g_art.queue,&g_art.warm,&g_art.fetch})
        std::erase_if(*queue,[&](const Asset& a){ return stale(a.first,a.second); });
    g_art.catalog = std::move(next);
}

// ---------------------------------------------------------------------------
// Where the art actually is
// ---------------------------------------------------------------------------
inline std::string UrlEncode(const std::string& in)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(in.size() * 3);
    for (unsigned char c : in) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
            out.push_back((char)c);
        else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

// Ask Steam where this title's asset lives, for the titles whose art is behind
// a content hash. Returns "" for "Steam does not have one", which the caller
// treats exactly as a 404 on the flat path -- an absence, not a failure.
//
// One request per title, and only for titles the flat path has already refused,
// so a library of 171 costs about 20 of these once and nothing afterwards: the
// bytes land in the disk cache and neither path is walked again. GetItems does
// take a batch of ids, and if this ever runs at a size where that matters, the
// place to batch it is the prefetch queue, not here.
inline std::string ResolveAssetUrl(uint32_t app, int kind, bool& absent)
{
    const std::string body =
        "{\"ids\":[{\"appid\":" + std::to_string(app) + "}],"
        "\"context\":{\"language\":\"english\",\"country_code\":\"US\"},"
        "\"data_request\":{\"include_assets\":true}}";
    std::vector<uint8_t> b;
    std::string why;
    uint64_t got = 0;
    if (!ghrepo::HttpGet(std::string(kStoreApi) + UrlEncode(body), kMaxJsonBytes,
                         &b, nullptr, nullptr, &got, why) || b.size() < 16)
        return {};

    const auto path = StoreAssetPath(app,
        std::string_view(reinterpret_cast<const char*>(b.data()),b.size()), kind == GH_ART_HERO, absent);
    return path.empty() ? std::string{} : std::string(kAssetHost) + path;
}

// Fetch one asset: the flat path, then the hashed one, then give up.
//
// `absent` separates "Steam has no such asset" from "this console could not
// ask", because only the first may be remembered -- a dropped association that
// wrote absent markers would blank a wall for fourteen days. A 4xx from BOTH
// paths is an absence; anything else is this attempt failing.
inline bool FetchAsset(uint32_t app, int kind, std::vector<uint8_t>& bytes,
                       bool& absent, std::string& why)
{
    absent = false;
    bytes.clear();
    why.clear();
    uint64_t got = 0;
    if (kind == GH_ART_STORE) {
        std::string url;
        {
            std::lock_guard lock(g_art.mu);
            auto entry = g_art.catalog.find(app);
            if (entry == g_art.catalog.end()) return false;
            url = entry->second;
        }
        auto readImage = [&](const std::string& address) {
            bytes.clear();
            why.clear();
            return ghrepo::HttpGet(address,kCatalogMaxBytes,&bytes,nullptr,nullptr,&got,why,
                                   nullptr,0,0,nullptr,false) && bytes.size() > 64;
        };
        // Search can supply only a very small capsule. Prefer a full header
        // on a television and keep the actual capsule for hash-only titles.
        if (url.ends_with("/capsule_231x87.jpg") || url.ends_with("/capsule_184x69.jpg")) {
            if (readImage(CatalogImageUrl(app,{}))) return true;
            if (!MissingAsset(why)) return false;
        }
        if (readImage(url)) return true;
        absent = MissingAsset(why);
        return false;
    }
    const std::string flat = std::string(kHost) + std::to_string(app) + "/" + AssetName(kind);
    if (ghrepo::HttpGet(flat, kMaxFetchBytes, &bytes, nullptr, nullptr, &got, why) &&
        bytes.size() > 64)
        return true;

    // Not a 4xx: the network, not the asset. Do not spend a second request on it.
    if (!MissingAsset(why)) return false;

    const std::string url = ResolveAssetUrl(app, kind, absent);
    if (!url.empty()) {
        bytes.clear();
        why.clear();
        if (ghrepo::HttpGet(url, kMaxFetchBytes, &bytes, nullptr, nullptr, &got, why) && bytes.size() > 64) {
            ++g_art.resolved;
            return true;
        }
        absent = MissingAsset(why);
    }
    if (kind == GH_ART_HERO) {
        // A valid public wide header is a useful banner for older games.
        const auto header = std::string(kHost) + std::to_string(app) + "/header.jpg";
        bytes.clear();
        why.clear();
        if (ghrepo::HttpGet(header, kMaxFetchBytes, &bytes, nullptr, nullptr, &got, why) && bytes.size() > 64)
            return true;
        absent = absent && MissingAsset(why);
    }
    return false;
}

constexpr uint64_t kRetryMs = 30000;

inline void FinishUnavailable(Asset asset, bool temporary)
{
    std::lock_guard lock(g_art.mu);
    if (auto* it = Find(asset.first, asset.second); it && it->state == kQueued) {
        it->state = kAbsent;
        it->retryAt = temporary ? GetTickCount64() + kRetryMs : 0;
    }
}

inline bool DecodeAsset(const std::vector<uint8_t>& bytes, int kind,
                        std::vector<uint8_t>& pixels, uint32_t& w, uint32_t& h)
{
    return DecodeToPixels(bytes, TargetW(kind), pixels, w, h, 8ull * 1024 * 1024, kind == GH_ART_STORE);
}

inline void PublishPixels(Asset asset, std::vector<uint8_t> pixels, uint32_t w, uint32_t h)
{
    std::lock_guard lock(g_art.mu);
    if (!Allowed(asset)) return;
    if (auto* it = Find(asset.first, asset.second); it && it->state == kQueued) {
        it->w = w; it->h = h;
        it->px = std::move(pixels);
        it->state = kPixels;
    }
}

// Disk and network use separate workers. An unreachable Steam CDN must never
// block reading the next already-local picture behind a DNS or HTTP timeout.
inline void LoadLocal(Asset asset, bool visible)
{
    const auto [app,kind] = asset;
    std::vector<uint8_t> bytes, pixels;
    uint32_t w = 0, h = 0;
    // A previously archived public banner is also useful in the Store offline.
    const auto name = LocalName(app,kind == GH_ART_STORE ? GH_ART_HERO : kind);
    for (const auto* dir : {&g_art.dir, &g_art.alternate}) {
        if (dir->empty()) continue;
        if (ghrepo::ReadFileAll(*dir + name, bytes, kMaxFetchBytes) &&
            DecodeAsset(bytes,kind,pixels,w,h)) {
            PublishPixels(asset,std::move(pixels),w,h);
            return;
        }
    }
    if (kind != GH_ART_STORE && CurrentAbsence(app,kind)) {
        FinishUnavailable(asset,false);
        return;
    }
    std::lock_guard lock(g_art.mu);
    auto* it = Find(app,kind);
    if (!it || it->state != kQueued) return;
    if (!Allowed(asset) || GetTickCount64() < g_art.retryNetworkAt ||
        g_art.fetch.size() >= kQueueMax + kWarmMax) {
        it->state = kAbsent;
        it->retryAt = GetTickCount64() + kRetryMs;
        return;
    }
    if (visible) g_art.fetch.push_back(asset);
    else g_art.fetch.push_front(asset);
    g_art.fetchCv.notify_one();
}

inline void WorkerLoop()
{
    for (;;) {
        Asset asset;
        bool visible;
        {
            std::unique_lock lock(g_art.mu);
            g_art.cv.wait(lock, [] { return g_art.stop || !g_art.queue.empty() || !g_art.warm.empty(); });
            if (g_art.stop) return;
            visible = !g_art.queue.empty();
            auto& queue = visible ? g_art.queue : g_art.warm;
            asset = queue.back();
            queue.pop_back();
            if (!Allowed(asset)) continue;
        }
        try { LoadLocal(asset,visible); }
        catch (...) { FinishUnavailable(asset,true); }
    }
}

enum class SaveResult { AlreadyLocal, Fetched, Retry, Storage, TransferActive };

// Try each writable volume once for this file. File-specific failures such
// as a locked destination must not cancel the rest of the library pass.
inline SaveResult WriteArchiveFile(const std::wstring& name, const std::string& data)
{
    bool hadRoom = false;
    for (const auto* dir : {&g_art.dir, &g_art.alternate}) {
        const auto reserve = dir == &g_art.dir ? g_art.reserve : g_art.alternateReserve;
        if (dir->empty() || !HasTravelSpace(*dir,reserve,data.size())) continue;
        hadRoom = true;
        if (TransfersActive()) return SaveResult::TransferActive;
        if (ghrepo::WriteFileAtomic(*dir + name,data)) return SaveResult::Fetched;
    }
    return hadRoom ? SaveResult::Retry : SaveResult::Storage;
}

inline bool StoredImage(const std::wstring& path)
{
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) &&
           !(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !fa.nFileSizeHigh &&
           fa.nFileSizeLow > 64 && fa.nFileSizeLow <= kMaxFetchBytes;
}

// Catalog entries exist only while browsing a response. Never archive them
// or let a late HTTP reply repopulate a row after the player leaves it.
template<class Fetch>
inline SaveResult FetchCatalogImage(uint32_t app, Fetch& fetch)
{
    std::string url;
    {
        std::lock_guard lock(g_art.mu);
        const auto entry = g_art.catalog.find(app);
        if (entry == g_art.catalog.end()) return SaveResult::AlreadyLocal;
        url = entry->second;
    }
    std::string why;
    std::vector<uint8_t> bytes, pixels;
    uint32_t w = 0, h = 0;
    bool absent = false;
    const bool decoded = fetch(app,GH_ART_STORE,bytes,absent,why) && bytes.size() <= kCatalogMaxBytes &&
                         DecodeAsset(bytes,GH_ART_STORE,pixels,w,h);
    std::lock_guard lock(g_art.mu);
    const auto current = g_art.catalog.find(app);
    Item* it = Find(app,GH_ART_STORE);
    if (!it || it->state != kQueued || current == g_art.catalog.end() || current->second != url)
        return SaveResult::AlreadyLocal;
    if (!decoded) {
        it->state = kAbsent;
        it->retryAt = absent ? 0 : GetTickCount64() + kRetryMs;
        return SaveResult::Retry;
    }
    it->w = w; it->h = h; it->px = std::move(pixels); it->state = kPixels;
    return SaveResult::Fetched;
}

template<class Fetch>
inline SaveResult FetchOne(Asset asset, bool demanded, Fetch fetch)
{
    const auto [app,kind] = asset;
    if (kind == GH_ART_STORE)
        return demanded ? FetchCatalogImage(app,fetch) : SaveResult::AlreadyLocal;
    const auto name = LocalName(app,kind);
    if (!demanded) {
        if (StoredImage(g_art.dir + name) || (!g_art.alternate.empty() &&
            StoredImage(g_art.alternate + name))) return SaveResult::AlreadyLocal;
        if (CurrentAbsence(app,kind)) return SaveResult::AlreadyLocal;
        if (TransfersActive()) return SaveResult::TransferActive;
        if (!HasTravelSpace(g_art.dir,g_art.reserve,1) &&
            !HasTravelSpace(g_art.alternate,g_art.alternateReserve,1)) return SaveResult::Storage;
    }
    std::vector<uint8_t> bytes, pixels;
    uint32_t w = 0, h = 0;
    std::string why;
    bool absent = false;
    const bool fetched = fetch(app,kind,bytes,absent,why);
    // A download may have started during HTTP. Defer background decoding and
    // disk use until the transfer releases the space it reserved.
    if (!demanded && TransfersActive()) return SaveResult::TransferActive;
    const bool decoded = fetched && DecodeAsset(bytes,kind,pixels,w,h);
    {
        std::lock_guard lock(g_art.mu);
        if (!Allowed(asset)) return SaveResult::AlreadyLocal;
        if (!fetched && !absent && !MissingAsset(why))
            g_art.retryNetworkAt = GetTickCount64() + kRetryMs;
    }
    if (!decoded) {
        if (absent) {
            WriteArchiveFile(LocalName(app,kind,true),{});
            ++g_art.missing;
        } else if (g_art.failed.fetch_add(1) == 0) {
            Log("art temporarily unavailable for app " + std::to_string(app));
        }
        if (demanded) FinishUnavailable(asset,!absent);
        return absent ? SaveResult::Fetched : SaveResult::Retry;
    }
    // A visible game can display the image even if its atomic write fails.
    // Keep all existing offline pages and leave failed saves eligible to retry.
    SaveResult result = SaveResult::TransferActive;
    if (!TransfersActive())
        result = WriteArchiveFile(name,std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size()));
    if (result == SaveResult::Fetched) {
        const auto marker = LocalName(app,kind,true);
        DeleteFileW((g_art.dir + marker).c_str());
        if (!g_art.alternate.empty()) DeleteFileW((g_art.alternate + marker).c_str());
    }
    ++g_art.fetched;
    PublishPixels(asset,std::move(pixels),w,h);
    return result;
}

template<class Fetch>
inline void RunNetwork(Fetch fetch)
{
    for (;;) {
        Asset asset;
        bool demanded;
        uint64_t generation;
        {
            std::unique_lock lock(g_art.mu);
            g_art.fetchCv.wait(lock, [] { return g_art.stop || !g_art.fetch.empty() || !g_art.prefetch.empty(); });
            if (g_art.stop) return;
            demanded = !g_art.fetch.empty();
            auto readyAt = g_art.retryNetworkAt;
            if (!demanded)
                readyAt = (std::max)({readyAt,g_art.nextBackgroundAt,g_art.prefetch.front().readyAt});
            const auto now = GetTickCount64();
            if (now < readyAt) {
                g_art.fetchCv.wait_for(lock, std::chrono::milliseconds(readyAt - now));
                continue; // a newly visible title can wake a paused background worker
            }
            if (demanded) {
                asset = g_art.fetch.back();
                g_art.fetch.pop_back();
                auto* it = Find(asset.first,asset.second);
                if (!it || it->state != kQueued) continue;
            } else {
                asset = g_art.prefetch.front().asset;
                g_art.prefetch.pop_front();
            }
            if (!Allowed(asset)) continue;
            generation = g_art.generation;
        }
        auto outcome = SaveResult::Retry;
        try { outcome = FetchOne(asset,demanded,fetch); }
        catch (...) { if (demanded) FinishUnavailable(asset,true); }
        if (demanded || outcome == SaveResult::AlreadyLocal) continue;
        std::lock_guard lock(g_art.mu);
        if (generation != g_art.generation || !Allowed(asset.first)) continue;
        const auto now = GetTickCount64();
        if (outcome == SaveResult::Storage || outcome == SaveResult::TransferActive) {
            // Space can return while Nexia is still open. Pause only background
            // requests, retaining the title which could not be saved.
            g_art.prefetch.push_front({asset,0});
            g_art.nextBackgroundAt = now + (outcome == SaveResult::TransferActive ? 1000 : kRetryMs);
        } else {
            if (outcome == SaveResult::Retry)
                g_art.prefetch.push_back({asset,now + 5 * 60 * 1000});
            // Pace requests to Steam without slowing down on-console disk hits.
            g_art.nextBackgroundAt = now + 300;
        }
    }
}

inline void NetworkLoop() { RunNetwork(FetchAsset); }

// ---------------------------------------------------------------------------
// The UI side
// ---------------------------------------------------------------------------
// Drop the least recently drawn bitmaps once there are too many live. Covers
// and heroes are counted separately: three heroes is already 9 MB, and letting
// them share one budget with the wall would evict the whole wall whenever the
// title screen was opened.
inline void EvictLocked(int kind, int cap)
{
    for (;;) {
        int live = 0;
        Item* oldest = nullptr;
        for (auto& it : g_art.items) {
            if (it.kind != kind || it.state != kReady || !it.bmp) continue;
            ++live;
            if (!oldest || it.used < oldest->used) oldest = &it;
        }
        if (live <= cap || !oldest) return;
        oldest->bmp.reset();
        oldest->state = kUnknown;      // ask again if it comes back on screen
    }
}

// Turn a decoded item's pixels into a drawable D2D bitmap. The caller holds
// `lk`; this unlocks around CreateBitmap, because that call can take a moment
// and the worker should not be waiting on the UI thread's D2D.
//
// Both the drawn path and the warm path come through here, so there is one
// implementation of "pixels become a bitmap" rather than two that could drift.
// Returns the bitmap, or nullptr if it could not be made.
inline ID2D1Bitmap* MakeReady(Item* it, std::unique_lock<std::mutex>& lk)
{
    if (!it || it->state != kPixels || !g_ghUi.dc) return nullptr;

    std::vector<uint8_t> px = std::move(it->px);
    const uint32_t w = it->w, h = it->h;
    const uint32_t a = it->app; const int k = it->kind;
    it->px.clear();
    lk.unlock();

    GhCom<ID2D1Bitmap> bmp;
    const D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
    const HRESULT hr = g_ghUi.dc->CreateBitmap(D2D1::SizeU(w, h), px.data(), w * 4, &bp, bmp.put());

    lk.lock();
    Item* again = Find(a, k);                 // the vector may have grown meanwhile
    if (!again) return nullptr;
    if (FAILED(hr) || !bmp) { again->state = kAbsent; again->retryAt = GetTickCount64() + kRetryMs; return nullptr; }
    again->bmp = bmp;
    again->state = kReady;
    // Provide and Warm stamp the actual request. A late upload from a
    // previous page must not displace a banner still being drawn on Home.
    EvictLocked(k, k == GH_ART_STORE ? kCatalogBitmaps : k == GH_ART_HERO ? kMaxHeroes : kMaxCovers);
    again = Find(a, k);
    return again ? again->bmp.get() : nullptr;
}

// Called once per frame by the page that draws art, before drawing it.
inline void BeginFrame()
{
    std::unique_lock<std::mutex> lk(g_art.mu);
    ++g_art.frame;
    g_art.decodedThisFrame = 0;
    if (!g_ghUi.dc) return;

    // Make bitmaps for covers that are decoded but not on screen yet, so the
    // row below the fold is drawable the moment it scrolls up rather than
    // starting its upload then. Most recently wanted first, which is the margin
    // nearest the viewport; a warm item the user has scrolled away from falls
    // behind on `used` and waits, which is what we want.
    for (int n = 0; n < kPromotePerFrame; ++n) {
        Item* best = nullptr;
        for (auto& it : g_art.items)
            if (it.state == kPixels && (!best || it.used > best->used)) best = &it;
        if (!best) break;
        MakeReady(best, lk);                  // unlocks and relocks; `best` dies here
    }

    // What the wall is costing, in frames where a cover that DOES exist was
    // drawn as its plate because the art had not caught up. That is the one
    // fault this file is here to prevent, and without a number the only
    // instrument is somebody's eye on a television.
    //
    // It counts frames, not covers: one cover plated for ten frames is ten.
    // That is deliberate -- what is noticeable is how long the wrong thing was
    // on screen, not how many tiles were involved.
    //
    // Said when it moves, and otherwise every 1800 frames (~30 s) so there is
    // always a current reading. An earlier version spoke ONLY when the number
    // moved, which meant it went silent exactly when the warming was working:
    // a healthy wall and a closed page looked identical in the diag, and the
    // only reading on file was the one from before the margin had filled.
    // Built under the lock but logged outside it: the worker should not wait on
    // the diag's disk write.
    std::string line;
    const int lt = g_art.late.load();
    const bool moved = (lt != g_art.saidLate);
    if (g_art.frame >= g_art.saidLateFrame + (moved ? 300 : 1800)) {
        int ready = 0, pend = 0, gone = 0;
        for (const auto& it : g_art.items) {
            if (it.state == kReady) ++ready;
            else if (it.state == kQueued || it.state == kPixels) ++pend;
            else if (it.state == kAbsent) ++gone;
        }
        line = "wall: late=" + std::to_string(lt) + " frame(s)" +
               (moved ? " (+" + std::to_string(lt - (g_art.saidLate < 0 ? 0 : g_art.saidLate)) + ")"
                      : std::string(" (steady)")) +
               ", live=" + std::to_string(ready) +
               " pending=" + std::to_string(pend) +
               " warm=" + std::to_string(g_art.warm.size()) +
               " none=" + std::to_string(gone);
        g_art.saidLate = lt;
        g_art.saidLateFrame = g_art.frame;
    }
    lk.unlock();
    if (!line.empty()) Log(line);
}

// The GhUiArtFn the UI system calls. Never blocks, never touches the network,
// and answers nullptr for everything it does not already hold -- which is the
// cue for the caller to draw the typographic plate.
inline ID2D1Bitmap* Provide(void* /*ctx*/, uint32_t app, int kind)
{
    if (!app || !g_art.running.load() || !g_ghUi.dc) return nullptr;
    if (kind < 0 || kind >= GH_ART_KINDS) return nullptr;

    std::unique_lock<std::mutex> lk(g_art.mu);
    if (!Allowed({app,kind})) return nullptr;
    Item* it = Find(app, kind);
    if (!it) {
        g_art.items.push_back(Item{});
        it = &g_art.items.back();
        it->app = app; it->kind = kind; it->state = kUnknown;
    }
    it->used = g_art.frame;
    if (it->state == kAbsent && it->retryAt && GetTickCount64() >= it->retryAt) it->state = kUnknown;

    switch (it->state) {
    case kReady:
        return it->bmp.get();
    case kAbsent:
        return nullptr;                       // no art exists; the plate IS the answer
    case kQueued:
        if (kind == GH_ART_COVER) g_art.late.fetch_add(1);
        return nullptr;
    case kPixels: {
        if (g_art.decodedThisFrame >= kDecodePerFrame) {
            if (kind == GH_ART_COVER) g_art.late.fetch_add(1);
            return nullptr;
        }
        ++g_art.decodedThisFrame;
        return MakeReady(it, lk);
    }
    case kUnknown:
    default:
        if ((int)g_art.queue.size() >= kQueueMax) {
            // The oldest request loses its place. Put it back to kUnknown as it
            // goes, or it would sit in kQueued for ever with nothing coming:
            // the page asks once per frame, so it will simply ask again.
            const auto drop = g_art.queue.front();
            g_art.queue.pop_front();
            if (Item* d = Find(drop.first, drop.second))
                if (d->state == kQueued) d->state = kUnknown;
            it = Find(app, kind);                 // Find may not have moved it, but be exact
            if (!it) return nullptr;
        }
        it->state = kQueued;
        g_art.queue.push_back({ app, kind });
        g_art.cv.notify_one();
        if (kind == GH_ART_COVER) g_art.late.fetch_add(1);
        return nullptr;
    }
}

// The GhUiArtWarmFn the UI system calls for tiles that are NOT being drawn --
// the rows just outside the viewport. Same pipeline as Provide, one lane down:
// fetch, decode, and (via BeginFrame) a bitmap, so that by the time the row
// scrolls up there is nothing left to do but draw it.
//
// Called for every off-screen tile of every frame, so the common case -- we
// already have it, or already asked -- has to be a lock and two compares.
inline void Warm(void* /*ctx*/, uint32_t app, int kind)
{
    if (!app || !g_art.running.load()) return;
    if (kind < 0 || kind >= GH_ART_KINDS) return;

    std::lock_guard<std::mutex> lk(g_art.mu);
    if (!Allowed({app,kind})) return;
    Item* it = Find(app, kind);
    if (!it) {
        g_art.items.push_back(Item{});
        it = &g_art.items.back();
        it->app = app; it->kind = kind; it->state = kUnknown;
    }
    // Being beside the viewport counts as being used, or the LRU would drop the
    // margin we just paid for. A cover the user scrolls away from stops being
    // warmed, goes stale on `used` by itself, and is evicted in its turn.
    it->used = g_art.frame;
    if (it->state != kUnknown) return;        // ready, queued, decoding, or absent

    if ((int)g_art.warm.size() >= kWarmMax) {
        // Oldest loses its place, exactly as in Provide: back to kUnknown as it
        // goes, or it would sit in kQueued for ever with nothing coming.
        const auto drop = g_art.warm.front();
        g_art.warm.pop_front();
        if (Item* d = Find(drop.first, drop.second))
            if (d->state == kQueued) d->state = kUnknown;
        it = Find(app, kind);
        if (!it) return;
    }
    it->state = kQueued;
    g_art.warm.push_back({ app, kind });
    g_art.cv.notify_one();
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------
// Recompute public media scope on each enumeration, including account changes.
// The stored images remain on disk but cannot drive library membership.
inline void Allow(const std::vector<uint32_t>& apps, const std::vector<uint32_t>& local)
{
    std::lock_guard<std::mutex> lk(g_art.mu);
    LibraryAccess access{{apps.begin(),apps.end()}, {local.begin(),local.end()}};
    if (g_art.access.owned == access.owned && g_art.access.local == access.local) return;
    auto before = std::move(g_art.access);
    g_art.access = std::move(access);
    for (auto& item : g_art.items) {
        if (item.kind == GH_ART_STORE) continue;
        if (!Readable(item.app)) { item.bmp.reset(); item.px.clear(); item.state = kUnknown; }
        else if ((item.state == kAbsent && item.retryAt) ||
                 (item.state == kQueued && before.Fetch(item.app) != Allowed(item.app))) item.state = kUnknown;
    }
}

// Lower-priority disk prefetch. A stable library enumeration should not
// restart the archive pass. Draw requests always take precedence.
inline void Prefetch(const std::vector<uint32_t>& order)
{
    if (!g_art.running || !g_art.reserve) return;
    std::lock_guard lock(g_art.mu);
    if (order == g_art.previousOrder) return;
    g_art.previousOrder = order;
    ++g_art.generation;
    g_art.nextBackgroundAt = 0;
    g_art.prefetch.clear();
    for (uint32_t app : order) {
        if (!Allowed(app)) continue;
        g_art.prefetch.push_back({{app,GH_ART_COVER},0});
        g_art.prefetch.push_back({{app,GH_ART_HERO},0});
    }
    g_art.fetchCv.notify_one();
}

inline void AllowAll(bool on)                      // the preview harness only
{
    std::lock_guard<std::mutex> lk(g_art.mu);
    g_art.allowAll = on;
}

// An absent marker means "Steam has no such asset". Until 0.0.944.0 it meant
// something weaker and wrong -- "the flat CDN path has no such asset" -- and
// that is exactly the case the hashed path now answers. Every marker written
// by an older build is therefore a claim this build can disprove, so they go,
// once, the first time a build that knows about the store API starts. Without
// this a console that already has the covers blanked keeps them blanked for
// the fourteen days the markers are honoured for.
//
// The stamp is a file and not a setting because the cache is the only state
// this decision concerns: delete the cache directory and the question is moot.
inline void ForgetStaleAbsences(const std::wstring& dir)
{
    const std::wstring stamp = dir + L"absence.rule3";
    if (GetFileAttributesW(stamp.c_str()) != INVALID_FILE_ATTRIBUTES) return;

    int gone = 0;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"*.none").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (DeleteFileW((dir + fd.cFileName).c_str())) ++gone;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    HANDLE t = CreateFileW(stamp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (t != INVALID_HANDLE_VALUE) CloseHandle(t);
    if (gone)
        Log("forgot " + std::to_string(gone) + " remembered absence(s): they were "
            "recorded before transient store errors were distinguished");
}

inline bool PrepareArchive(const std::wstring& dir)
{
    if (dir.empty()) return false;
    auto path = dir;
    while (!path.empty() && path.back() == L'\\') path.pop_back();
    CreateDirectoryW(path.c_str(),nullptr);
    const auto probe = dir + L"writable." + std::to_wstring(GetCurrentProcessId());
    if (!ghrepo::WriteFileAtomic(probe,{})) return false;
    DeleteFileW(probe.c_str());
    ForgetStaleAbsences(dir);
    return true;
}

inline bool VolumeSerial(std::wstring path, uint64_t& serial)
{
    while (!path.empty() && path.back() == L'\\') path.pop_back();
    HANDLE dir = CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if (dir == INVALID_HANDLE_VALUE) return false;
    FILE_ID_INFO id{};
    const bool known = GetFileInformationByHandleEx(dir,FileIdInfo,&id,sizeof(id)) != 0;
    if (known) serial = id.VolumeSerialNumber;
    CloseHandle(dir);
    return known;
}

// dir ends in a separator. A zero reserve enables reading previously saved
// images from either location even when both volumes are read-only.
inline bool Init(const std::wstring& dir, const std::wstring& alternate, uint64_t reserve, void (*log)(const std::string&),
                 bool (*transfersActive)() = nullptr, uint64_t alternateReserve = 0)
{
    if (g_art.running.load()) return true;
    g_art.log = log;
    g_art.transfersActive = transfersActive;
    g_art.dir = dir;
    g_art.alternate = alternate;
    g_art.reserve = reserve;
    g_art.alternateReserve = 0;
    g_art.sharedReserve = 0;
    if (reserve) {
        if (!PrepareArchive(dir)) return false;
        if (alternateReserve && PrepareArchive(alternate)) {
            g_art.alternateReserve = alternateReserve;
            uint64_t first = 0, second = 0;
            if (!VolumeSerial(dir,first) || !VolumeSerial(alternate,second) || first == second)
                g_art.sharedReserve = (std::max)(reserve,alternateReserve);
        }
    }
    g_art.stop = false;
    try {
        g_art.worker = std::thread(&WorkerLoop);
        g_art.network = std::thread(&NetworkLoop);
    } catch (...) {
        { std::lock_guard lock(g_art.mu); g_art.stop = true; }
        g_art.cv.notify_all();
        if (g_art.worker.joinable()) g_art.worker.join();
        return false;
    }
    g_art.running = true;
    GhUiSetArtProvider(&Provide, nullptr);
    GhUiSetArtWarmer(&Warm, nullptr);
    Log("ready, free space reserved " + std::to_string(reserve >> 20) + " MiB");
    return true;
}

inline void Shutdown()
{
    if (!g_art.running.load()) return;
    { std::lock_guard lock(g_art.mu); g_art.stop = true; }
    g_art.cv.notify_all();
    g_art.fetchCv.notify_all();
    if (g_art.network.joinable()) g_art.network.join();
    if (g_art.worker.joinable()) g_art.worker.join();
    g_art.running.store(false);
    GhUiSetArtProvider(nullptr, nullptr);
    GhUiSetArtWarmer(nullptr, nullptr);
    std::lock_guard<std::mutex> lk(g_art.mu);
    g_art.items.clear();
    g_art.queue.clear();
    g_art.warm.clear();
    g_art.prefetch.clear();
    g_art.fetch.clear();
    g_art.previousOrder.clear();
    g_art.access = {};
    g_art.catalog.clear();
    g_art.retryNetworkAt = 0;
    g_art.nextBackgroundAt = 0;
}

// One line for the diag, on demand: what the session actually fetched.
inline std::string Stats()
{
    int ready = 0, queued = 0, absent = 0;
    size_t pre = 0;
    {
        std::lock_guard<std::mutex> lk(g_art.mu);
        pre = g_art.prefetch.size();
        for (const auto& it : g_art.items) {
            if (it.state == kReady) ++ready;
            else if (it.state == kQueued || it.state == kPixels) ++queued;
            else if (it.state == kAbsent) ++absent;
        }
    }
    return "live=" + std::to_string(ready) + " pending=" + std::to_string(queued) +
           " prefetch=" + std::to_string(pre) +
           " none=" + std::to_string(absent) + " fetched=" + std::to_string(g_art.fetched.load()) +
           " resolved=" + std::to_string(g_art.resolved.load()) +
           " miss=" + std::to_string(g_art.missing.load()) +
           " failed=" + std::to_string(g_art.failed.load()) +
           " late=" + std::to_string(g_art.late.load());
}

}  // namespace ghart
