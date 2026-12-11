// Compile the actual store workers against an on-disk temporary directory and
// controlled public metadata transport. All fixtures are synthetic.
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <memory>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <vector>
#include "gh_store_details.h"

using ULONGLONG = uint64_t;
static std::atomic<ULONGLONG> ticks = 1;
static ULONGLONG GetTickCount64() { return ticks.load(); }
using DWORD = uint32_t;
static std::wstring kLocalState, kDevRoot;
static std::filesystem::path HostPath(std::wstring path) {
    std::replace(path.begin(), path.end(), L'\\', L'/');
    return path;
}
static void CreateDirectoryW(const wchar_t* path, void*) { std::filesystem::create_directory(HostPath(path)); }
static std::atomic<bool> transfers = false;
static uint32_t syntheticLast = 0;
static uint32_t SavedFixture(const std::wstring& path) {
    if (!syntheticLast) return 0;
    const auto prefix = kLocalState + L"nexia_store_app_";
    if (!path.starts_with(prefix) || !path.ends_with(L".json")) return 0;
    const auto app = std::stoul(path.substr(prefix.size()));
    return app >= 10000 && app < syntheticLast ? static_cast<uint32_t>(app) : 0;
}
namespace ghart {
struct { std::mutex mu; std::set<uint32_t> readable, allowed; } g_art;
bool Readable(uint32_t id) { return g_art.readable.count(id); }
bool Allowed(uint32_t id) { return g_art.allowed.count(id); }
std::atomic<uint64_t> age = 0;
bool FileAgeDays(const std::wstring& path, uint64_t* days, uint64_t* modified = nullptr) {
    if (SavedFixture(path)) {
        if (days) *days = 0;
        if (modified) *modified = 100;
        return true;
    }
    const auto file = HostPath(path);
    if (!std::filesystem::exists(file)) return false;
    if (days) *days = age;
    if (modified) *modified = static_cast<uint64_t>(std::filesystem::last_write_time(file).time_since_epoch().count());
    return true;
}
constexpr uint64_t kTravelReserveDev = 256u << 20, kTravelReserveLocal = 64u << 20;
std::atomic<bool> devRoom{false}, localRoom{true};
bool HasTravelSpace(const std::wstring& dir, uint64_t reserve, uint64_t incoming) {
    assert(incoming && incoming <= 24u * 1024);
    assert((dir == kDevRoot && reserve == kTravelReserveDev) || (dir == kLocalState && reserve == kTravelReserveLocal));
    return dir == kDevRoot ? devRoom.load() : localRoom.load();
}
bool TransfersActive() { return transfers.load(); }
constexpr char kStoreApi[] = "public/";
std::string UrlEncode(const std::string& s) { return s; }
}
namespace ghrepo {
std::string JsonEsc(const std::string& s) {
    std::string out;
    for (char c : s) { if (c == '"' || c == '\\') out += '\\'; out += c; }
    return out;
}
bool ReadFileAll(const std::wstring& path, std::vector<uint8_t>& out, size_t limit) {
    if (auto app = SavedFixture(path)) {
        const auto cache = "{\"version\":1,\"app\":" + std::to_string(app) + ",\"description\":\"Saved\"}";
        out.assign(cache.begin(), cache.end());
        return true;
    }
    auto p = HostPath(path);
    if (!std::filesystem::exists(p) || std::filesystem::file_size(p) > limit) return false;
    std::ifstream f(p, std::ios::binary);
    out.assign(std::istreambuf_iterator<char>(f), {});
    return !f.bad();
}
std::atomic<bool> failWrites = false;
bool WriteFileAtomic(const std::wstring& path, const std::string& bytes) {
    if (failWrites) return false;
    auto temp = HostPath(path + L".tmp");
    std::ofstream(temp, std::ios::binary) << bytes;
    std::filesystem::rename(temp, HostPath(path));
    return true;
}
std::atomic<int> calls{};
std::string response, basic;
std::mutex wire;
std::condition_variable cv;
bool block = false, entered = false;
DWORD storeStatus = 200, basicStatus = 200;
std::map<uint32_t, std::string> fixtures;
std::vector<uint32_t> requested;
bool HttpRequest(const wchar_t* method, const std::string& url, const std::wstring&, const std::string&,
                 size_t limit, std::string* out, DWORD* status, std::string&) {
    assert(std::wstring(method) == L"GET");
    assert(limit == ghstore::MaxDocument);
    std::unique_lock lk(wire);
    ++calls;
    entered = true;
    cv.notify_all();
    cv.wait(lk, [] { return !block; });
    const bool store = url.starts_with(ghart::kStoreApi);
    const auto app = static_cast<uint32_t>(std::stoul(url.substr(store ? url.find("\"appid\":") + 8 : url.rfind('=') + 1)));
    if (app >= 201 && app <= 203)
        assert(url.find(store ? R"("country_code":"GB")" : "&cc=GB&") != std::string::npos);
    if (store) requested.push_back(app);
    const auto& data = store ? (fixtures.contains(app) ? fixtures.at(app) : response) : basic;
    *out = data;
    *status = store ? storeStatus : basicStatus;
    return *status > 0;

}
}
#include "gh_store_details_io.h"

// A catalog ID alone grants access only to the transient product reader.
namespace ghcatalog {
std::atomic<uint32_t> visibleThrough{0};
std::string Country() { return "GB"; }
bool Contains(uint32_t app) { return app >= 201 && app <= visibleThrough.load(); }
}
#include "gh_store_product_io.h"

static std::string document(uint32_t app, std::string_view extra) {
    return "{\"response\":{\"store_items\":[{\"success\":1,\"visible\":true,\"appid\":" +
        std::to_string(app) + std::string(extra) + "}]}}";
}
template<class Predicate> static void waitUntil(Predicate done) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done()) {
        assert(std::chrono::steady_clock::now() < until);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
static void idle() {
    waitUntil([] {
        auto& s = ghstore::State();
        std::lock_guard lock(s.mutex);
        if (!s.reading && !s.fetching) return true;
        // Deterministic clock: advance normal request pacing, never skip a
        // service backoff, an active download or a low-storage pause.
        if (!s.backoff && ticks.load() < s.serviceAt) {
            ticks = s.serviceAt;
            s.wake.notify_one();
        }
        return false;
    });
}
static void advance(uint64_t ms) {
    auto& state = ghstore::State();
    std::lock_guard lock(state.mutex);
    ticks += ms;
    state.wake.notify_one();
}
int main(int argc, char** argv) {
    using namespace ghstore;
    assert(argc == 2);
    kLocalState = std::filesystem::path(argv[1]).wstring() + L"/";
    kDevRoot = kLocalState + L"dev/";
    std::filesystem::create_directories(kDevRoot);
    ghart::g_art.readable = {17, 25, 33};
    ghart::g_art.allowed = {17, 25, 33};

    // IDs that collide in the old modulo-eight cache survive separate visits.
    const auto complete = R"(,"basic_info":{"short_description":"Controls &amp; calibration","developers":[{"name":"Example"}]},"reviews":{"summary_filtered":{"review_count":12,"percent_positive":83}},"trailers":{"highlights":[{"all_ages":true,"trailer_name":"Example","adaptive_trailers":[{"encoding":"hls_h264","cdn_path":"17/test.m3u8"}]}]},"private_unused":"discard-me")";
    ghrepo::response = document(17, complete);
    assert(Refresh(17) == Result::Checked);
    ghrepo::response = document(25, R"(,"basic_info":{"short_description":"Another title"})");
    assert(Refresh(25) == Result::Checked);
    const auto bytes = ReadDocument(CachePath(17), MaxCacheBytes);
    assert(bytes.find("discard-me") == std::string::npos);
    Details d;
    assert(Decode(17, bytes, d) && d.positive == 83 && d.developer == "Example" && d.trailers.size() == 1);
    assert(!Decode(25, bytes, d) && !Decode(17, std::string(MaxCacheBytes+1, 'x'), d));
    std::string unsafe = bytes;
    unsafe.replace(unsafe.find("17/test.m3u8"), 2, "25");
    assert(Decode(17, unsafe, d) && d.trailers.empty());

    // Offline read is still allowed for a managed local install. No HTTP calls.
    ghart::g_art.allowed.erase(17);
    int initial = ghrepo::calls;
    Request(17);
    idle();
    assert(Snapshot(17)->saved && Snapshot(17)->savedAge == 0 && Snapshot(17)->details.description == "Controls & calibration");
    assert(ghrepo::calls == initial);
    ghart::g_art.readable.erase(17);
    assert(!Snapshot(17));
    ghart::g_art.readable.insert(17);
    ghart::g_art.allowed.insert(17);
    ghart::age = 9;
    assert(Refresh(17) == Result::Checked); // mismatched app 25 from server
    assert(ReadDocument(CachePath(17), MaxCacheBytes) == bytes);
    ghrepo::response = document(17, "");
    assert(Refresh(17) == Result::Checked); // a valid but empty response cannot destroy a good record
    assert(ReadDocument(CachePath(17), MaxCacheBytes) == bytes);
    ghrepo::response.clear();
    ghrepo::storeStatus = 503;
    assert(Refresh(17) == Result::RetryService && ReadDocument(CachePath(17), MaxCacheBytes) == bytes);
    ghrepo::storeStatus = 200;

    // Preserve previous fields after a genuinely useful partial response.
    ghrepo::response = document(17, R"(,"basic_info":{"short_description":"Changed"})");
    assert(Refresh(17) == Result::Checked);
    bool fresh = false;
    auto p = ReadCached(17, fresh);
    assert(p.details.description == "Changed" && p.details.positive == 83 && p.details.trailers.size() == 1);

    // Pre-existing slots are usable offline and identity checked.
    ghrepo::WriteFileAtomic(kLocalState + L"nexia_store_1.json", document(33, R"(,"basic_info":{"short_description":"Legacy"})"));
    assert(ReadCached(33, fresh).details.description == "Legacy");
    assert(!ReadCached(41, fresh).available);

    // An in-flight bulk HTTP timeout must never delay reading another title.
    ghrepo::response.clear();
    { std::lock_guard lk(ghrepo::wire); ghrepo::entered = false; ghrepo::block = true; }
    Prefetch({33});
    waitUntil([] { std::lock_guard lk(ghrepo::wire); return ghrepo::entered; });
    Request(25);
    waitUntil([] { auto pg = Snapshot(25); return pg && pg->saved && pg->details.description == "Another title"; });
    { std::lock_guard lk(ghrepo::wire); ghrepo::block = false; }
    ghrepo::cv.notify_all();
    waitUntil([] { auto& st = State(); std::lock_guard lock(st.mutex); return st.serviceAt != 0; });
    advance(2000);
    idle();
    assert(Snapshot(25)->details.description == "Another title");

    // Successful disk writes choose development storage, then LocalState.
    ghart::devRoom = true;
    ghrepo::response = document(17, R"(,"basic_info":{"short_description":"Saved on development drive"})");
    assert(Refresh(17) == Result::Checked);
    assert(ReadCached(17, fresh).details.description == "Saved on development drive");
    ghart::devRoom = false;
    ghrepo::response = document(17, R"(,"basic_info":{"short_description":"Latest fallback"})");
    assert(Refresh(17) == Result::Checked);
    assert(ReadCached(17, fresh).details.description == "Latest fallback");
    ghart::localRoom = false;
    const auto beforeFull = ghrepo::calls.load();
    assert(Refresh(17) == Result::RetryStorage && ghrepo::calls == beforeFull);
    ghrepo::response = document(17, R"(,"basic_info":{"short_description":"Live only"})");
    assert(Refresh(17, true) == Result::RetryStorage);
    assert(ReadCached(17, fresh).details.description == "Latest fallback");
    ghart::localRoom = true;
    ghrepo::failWrites = true;
    assert(Refresh(17, true) == Result::RetryStorage);
    assert(ReadCached(17, fresh).details.description == "Latest fallback");
    ghrepo::failWrites = false;

    // An interrupted basic request keeps the useful part and retries the
    // description even though this record has just been written.
    ghrepo::basicStatus = 429;
    ghart::g_art.allowed.insert(34);
    ghart::g_art.readable.insert(34);
    ghrepo::response = document(34, R"(,"basic_info":{"developers":[{"name":"Example"}]})");
    assert(Refresh(34) == Result::RetryService);
    ghart::age = 0;
    auto partial = ReadCached(34, fresh);
    assert(!fresh && partial.savedAge == 0 && partial.details.developer == "Example");
    ghrepo::basicStatus = 200;
    ghrepo::basic = R"({"34":{"success":true,"data":{"steam_appid":34,"short_description":"Finished"}}})";
    assert(Refresh(34) == Result::Checked);
    assert(ReadCached(34, fresh).details.description == "Finished" && fresh);

    // No metadata HTTP while downloads have priority. Replacing the library
    // during the pause discards the old account's pending ID. A requested
    // page can still read and refresh in front of the unattended shelf.
    ghart::age = 0;
    for (uint32_t app : {100u, 101u, 102u, 103u}) {
        ghart::g_art.allowed.insert(app);
        ghart::g_art.readable.insert(app);
        ghrepo::fixtures[app] = document(app, R"(,"basic_info":{"short_description":"Travel page"})");
    }
    transfers = true;
    const int beforePause = ghrepo::calls;
    Prefetch({100,101});
    Prefetch({102,103});
    assert(ghrepo::calls == beforePause);
    Request(103);
    advance(2000);
    waitUntil([] { auto pg = Snapshot(103); return pg && pg->saved && pg->savedAge == 0; });
    assert(!std::filesystem::exists(HostPath(CachePath(100))) && !std::filesystem::exists(HostPath(CachePath(102))));
    transfers = false;
    advance(2000);
    waitUntil([] { return std::filesystem::exists(HostPath(CachePath(102))); });
    advance(2000);
    idle();

    // A 429 pauses all HTTP. The skipped game is retried without reopening
    // the library, and later games also complete.
    for (uint32_t app : {104u, 105u}) {
        ghart::g_art.allowed.insert(app);
        ghart::g_art.readable.insert(app);
        ghrepo::fixtures[app] = document(app, R"(,"basic_info":{"short_description":"Resumed"})");
    }
    ghrepo::storeStatus = 429;
    advance(2000);
    Prefetch({104,105});
    waitUntil([] { auto& st = State(); std::lock_guard lock(st.mutex); return st.backoff == 60000; });
    const auto after429 = ghrepo::calls.load();
    assert(!std::filesystem::exists(HostPath(CachePath(104))));
    advance(2000);
    { std::lock_guard lock(ghrepo::wire); assert(ghrepo::calls == after429); ghrepo::storeStatus = 200; }
    advance(60000);
    waitUntil([] { return std::filesystem::exists(HostPath(CachePath(105))); });
    waitUntil([] { auto& st = State(); std::lock_guard lock(st.mutex); return st.backoff == 0; });
    advance(2000);
    idle();
    assert(ReadCached(104, fresh).details.description == "Resumed");

    // The last owned game past BOTH historical limits gets saved without a
    // visit. All 8,225 titles are owned; the earlier ones already exist locally.
    std::vector<uint32_t> large;
    for (uint32_t i = 10000; i < 18225; ++i) large.push_back(i);
    const auto last = large.back();
    syntheticLast = last;
    ghart::g_art.allowed.insert(large.begin(), large.end());
    ghart::g_art.readable.insert(large.begin(), large.end());
    const auto beforeLarge = ghrepo::calls.load();
    ghrepo::fixtures[last] = document(last, R"(,"basic_info":{"short_description":"Last unvisited game"})");
    advance(2000);
    Prefetch(large);
    idle();
    assert(ReadCached(last, fresh).details.description == "Last unvisited game" && fresh);
    assert(ghrepo::calls == beforeLarge + 1);

    // A low-space pause preserves unfinished work and resumes it as soon as
    // the timer finds room.
    ghart::g_art.allowed.insert(35);
    ghart::g_art.readable.insert(35);
    ghrepo::fixtures[35] = document(35, R"(,"basic_info":{"short_description":"After space returned"})");
    ghart::localRoom = false;
    advance(2000);
    Prefetch({35});
    waitUntil([] { auto& st = State(); std::lock_guard lock(st.mutex); return !st.retry.empty() && st.bulkAt > ticks; });
    assert(ghrepo::calls == beforeLarge + 1);
    ghart::localRoom = true;
    advance(60001);
    idle();
    assert(ReadCached(35, fresh).details.description == "After space returned");
    // The prior account's in-flight reply must not create or expose a page
    // after switching to an account that excludes it.
    for (uint32_t app : {36u, 37u}) {
        ghart::g_art.allowed.insert(app);
        ghart::g_art.readable.insert(app);
        ghrepo::fixtures[app] = document(app, R"(,"basic_info":{"short_description":"Account switch"})");
    }
    { std::lock_guard lk(ghrepo::wire); ghrepo::entered = false; ghrepo::block = true; }
    advance(2000);
    Prefetch({36});
    waitUntil([] { std::lock_guard lk(ghrepo::wire); return ghrepo::entered; });
    { std::lock_guard lk(ghart::g_art.mu); ghart::g_art.allowed.erase(36); ghart::g_art.readable.erase(36); }
    Prefetch({37});
    { std::lock_guard lk(ghrepo::wire); ghrepo::block = false; }
    ghrepo::cv.notify_all();
    idle();
    assert(!ReadCached(36, fresh).saved && !Snapshot(36));
    assert(ReadCached(37, fresh).details.description == "Account switch");
    // The A/B/C selections share a single worker. A's late reply cannot
    // perform another fetch or replace C, and B is never fetched.
    ghcatalog::visibleThrough = 203;
    ghrepo::fixtures[201] = document(201, "");
    ghrepo::fixtures[203] = document(203, R"(,"reviews":{"summary_filtered":{"review_count":9,"percent_positive":89}})");
    ghrepo::basic = R"({"203":{"success":true,"data":{"steam_appid":203,"short_description":"Public listing"}}})";
    const auto beforeProducts = ghrepo::calls.load();
    { std::lock_guard lk(ghrepo::wire); ghrepo::entered = false; ghrepo::block = true; }
    ghproduct::Request(201);
    waitUntil([] { std::lock_guard lk(ghrepo::wire); return ghrepo::entered; });
    ghproduct::Request(202);
    ghproduct::Request(203);
    ghproduct::Request(203);
    assert(!ghproduct::Snapshot(201) && ghproduct::Snapshot(203)->loading);
    { std::lock_guard lk(ghrepo::wire); ghrepo::block = false; }
    ghrepo::cv.notify_all();
    waitUntil([] { auto pg = ghproduct::Snapshot(203); return pg && !pg->loading; });
    const auto product = ghproduct::Snapshot(203);
    assert(!product->failed && product->details.positive == 89 && product->details.description == "Public listing");
    assert(ghrepo::calls == beforeProducts + 3);
    assert(!Readable(203) && !CanFetch(203) && !Snapshot(203) && !ReadCached(203, fresh).available);

    ghcatalog::visibleThrough = 202;
    assert(!ghproduct::Snapshot(203));
    ghproduct::Request(203);
    assert(ghrepo::calls == beforeProducts + 3);
    ghrepo::fixtures[202] = document(201, R"(,"basic_info":{"short_description":"Wrong item"})");
    ghproduct::Request(202);
    waitUntil([] { auto pg = ghproduct::Snapshot(202); return pg && pg->failed; });
    assert(ghproduct::Snapshot(202)->details.description.empty());
    ghrepo::fixtures[202] = document(202, R"(,"basic_info":{"short_description":"Retry worked"})");
    ghproduct::Request(202);
    waitUntil([] { auto pg = ghproduct::Snapshot(202); return pg && !pg->loading; });
    assert(ghproduct::Snapshot(202)->details.description == "Retry worked");

    { std::lock_guard lk(ghrepo::wire); ghrepo::entered = false; ghrepo::block = true; }
    ghproduct::Request(201);
    waitUntil([] { std::lock_guard lk(ghrepo::wire); return ghrepo::entered; });
    ghproduct::Clear();
    { std::lock_guard lk(ghrepo::wire); ghrepo::block = false; }
    ghrepo::cv.notify_all();
    waitUntil([] { auto& reader = ghproduct::State(); std::lock_guard lock(reader.mutex); return !reader.running; });
    assert(!ghproduct::Snapshot(201));
    assert(ghrepo::calls == beforeProducts + 6);
    std::puts("Public product details, latest selection, retry, library isolation and close passed");
    std::puts("Automatic travel page storage, full-library coverage, priority, backoff and offline recovery passed");
}
