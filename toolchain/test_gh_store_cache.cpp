// Compile the actual store workers against an on-disk temporary directory and
// controlled public metadata transport. All fixtures are synthetic.
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>
#include "gh_store_details.h"

using ULONGLONG = uint64_t;
static std::atomic<ULONGLONG> ticks = 1;
static ULONGLONG GetTickCount64() { return ticks.load(); }
static std::wstring kLocalState;
namespace ghart {
struct { std::mutex mu; std::set<uint32_t> readable, allowed; } g_art;
bool Readable(uint32_t id) { return g_art.readable.count(id); }
bool Allowed(uint32_t id) { return g_art.allowed.count(id); }
std::atomic<uint64_t> age = 0;
bool FileAgeDays(const std::wstring& path, uint64_t* days) { *days = age; return std::filesystem::exists(path); }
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
    auto p = std::filesystem::path(path);
    if (!std::filesystem::exists(p) || std::filesystem::file_size(p) > limit) return false;
    std::ifstream f(p, std::ios::binary);
    out.assign(std::istreambuf_iterator<char>(f), {});
    return !f.bad();
}
bool WriteFileAtomic(const std::wstring& path, const std::string& bytes) {
    auto temp = std::filesystem::path(path + L".tmp");
    std::ofstream(temp, std::ios::binary) << bytes;
    std::filesystem::rename(temp, path);
    return true;
}
std::atomic<int> calls{};
std::string response, basic;
std::mutex wire;
std::condition_variable cv;
bool block = false, entered = false;
bool HttpGet(const std::string& url, size_t limit, std::vector<uint8_t>* out,
             void*, void*, void*, std::string&) {
    assert(limit == ghstore::MaxDocument);
    std::unique_lock lk(wire);
    ++calls;
    entered = true;
    cv.notify_all();
    cv.wait(lk, [] { return !block; });
    const auto& data = url.starts_with(ghart::kStoreApi) ? response : basic;
    out->assign(data.begin(), data.end());
    return !data.empty();
}
}
#include "gh_store_details_io.h"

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
    waitUntil([] { auto& s = ghstore::State(); std::lock_guard l(s.mutex); return !s.reading && !s.fetching; });
}
int main(int argc, char** argv) {
    using namespace ghstore;
    assert(argc == 2);
    kLocalState = std::filesystem::path(argv[1]).wstring() + L"/";
    ghart::g_art.readable = {17, 25, 33};
    ghart::g_art.allowed = {17, 25, 33};

    // IDs that collide in the old modulo-eight cache survive separate visits.
    const auto complete = R"(,"basic_info":{"short_description":"Controls &amp; calibration","developers":[{"name":"Example"}]},"reviews":{"summary_filtered":{"review_count":12,"percent_positive":83}},"trailers":{"highlights":[{"all_ages":true,"trailer_name":"Example","adaptive_trailers":[{"encoding":"hls_h264","cdn_path":"17/test.m3u8"}]}]},"private_unused":"discard-me")";
    ghrepo::response = document(17, complete);
    assert(Refresh(17));
    ghrepo::response = document(25, R"(,"basic_info":{"short_description":"Another title"})");
    assert(Refresh(25));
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
    assert(Snapshot(17)->saved && Snapshot(17)->details.description == "Controls & calibration");
    assert(ghrepo::calls == initial);
    ghart::g_art.readable.erase(17);
    assert(!Snapshot(17));
    ghart::g_art.readable.insert(17);
    ghart::g_art.allowed.insert(17);
    ghart::age = 9;
    assert(Refresh(17)); // mismatched app 25 from server
    assert(ReadDocument(CachePath(17), MaxCacheBytes) == bytes);
    ghrepo::response = document(17, "");
    assert(Refresh(17)); // a valid but empty response cannot destroy a good record
    assert(ReadDocument(CachePath(17), MaxCacheBytes) == bytes);
    ghrepo::response.clear();
    assert(!Refresh(17) && ReadDocument(CachePath(17), MaxCacheBytes) == bytes);

    // Preserve previous fields after a genuinely useful partial response.
    ghrepo::response = document(17, R"(,"basic_info":{"short_description":"Changed"})");
    assert(Refresh(17));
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
    idle();
    assert(Snapshot(25)->details.description == "Another title");
}
