// Exercises public discovery using the production state machine and synthetic I/O.
#include "gh_store_catalog.h"
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>

using DWORD = unsigned long;
using ULONGLONG = unsigned long long;
constexpr auto LOCALE_NAME_USER_DEFAULT = L"";
constexpr int LOCALE_SISO3166CTRYNAME = 1;
constexpr auto kLocalState = L"test/";
static int GetLocaleInfoEx(const wchar_t*,int,wchar_t* code,int)
{
    code[0]=L'G'; code[1]=L'B'; code[2]=0; return 3;
}
static ULONGLONG GetTickCount64() { return 500000; }
namespace fixture {
std::mutex mutex;
std::condition_variable cv;
std::vector<std::string> requested;
std::string reply, file;
int ready{}, status{};
constexpr char row[] = R"({"type":0,"id":1,"name":"A &amp; B","final_price":105,"currency":"GBP","extra_field":"unused","windows_available":true,"header_image":"https://example.test/placeholder.jpg"})";
const std::string feed = std::string(R"({"status":1,"new_releases":{"items":[)") + row + "," + row +
    R"(,{"type":2,"id":3,"name":"bundle"}]},"top_sellers":{"items":[{"type":0,"id":2,"name":"Two"}]},"specials":{"items":[]}})";
constexpr char search[] = R"({"total":3,"items":[{"id":9,"type":"app","name":"Nine","price":{"final":9900,"currency":"JPY"}},{"id":3,"type":"sub","name":"package"},{"id":8,"type":"app","name":"Elsewhere","platforms":{"windows":false}}]})";
void AwaitCount(int count)
{
    std::unique_lock lock(mutex);
    assert(cv.wait_for(lock,std::chrono::seconds(5),[&]{ return requested.size()>=size_t(count); }));
    assert(requested.size()==size_t(count));
}
void Reply(int code, std::string data)
{
    std::lock_guard lock(mutex);
    reply=std::move(data);
    status=code;
    ++ready;
    cv.notify_all();
}
}
namespace ghart {
std::string UrlEncode(const std::string& in) { return in=="a b" ? "a%20b" : in; }
}
namespace ghrepo {
std::string JsonEsc(const std::string& in) { return in; } // synthetic titles contain no quotes or escapes
bool WriteFileAtomic(const std::wstring& path, const std::string& data)
{
    assert(path==L"test/nexia_steam_catalog_GB.json");
    std::lock_guard lock(fixture::mutex);
    fixture::file=data;
    return true;
}
bool ReadFileAll(const std::wstring&, std::vector<uint8_t>& out, size_t limit)
{
    std::lock_guard lock(fixture::mutex);
    if (fixture::file.size()>limit || fixture::file.empty()) return false;
    out.assign(fixture::file.begin(),fixture::file.end());
    return true;
}
bool HttpRequest(const wchar_t* verb,const std::string& url,const std::wstring& headers,const std::string& body,
                 size_t limit,std::string* result,DWORD* status,std::string&)
{
    assert(std::wstring(verb)==L"GET" && headers.empty() && body.empty() && limit==ghcatalog::MaxDocument);
    assert(url.starts_with("https://store.steampowered.com/api/") && url.ends_with("cc=GB"));
    std::unique_lock lock(fixture::mutex);
    fixture::requested.push_back(url);
    fixture::cv.notify_all();
    if (!fixture::cv.wait_for(lock,std::chrono::seconds(5),[]{ return fixture::ready>0; })) std::abort();
    --fixture::ready;
    *result=fixture::reply;
    *status=fixture::status;
    return true;
}
}
#include "gh_store_catalog_io.h"

static std::shared_ptr<const ghcatalog::Page> Wait(bool loading, bool cached=false)
{
    const auto stop=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while (std::chrono::steady_clock::now()<stop) {
        auto page=ghcatalog::Snapshot();
        if (page && page->loading==loading && page->cached==cached) return page;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    std::abort();
}
int main(int argc, char** argv)
{
    using namespace ghcatalog;
    if (argc==3) {
        // Optional anonymous smoke test on independently retrieved Valve responses.
        std::ifstream file(argv[2]);
        std::string body((std::istreambuf_iterator<char>(file)),{});
        Browse browse;
        std::vector<Item> rows;
        if (std::string(argv[1])=="browse") return ParseBrowse(body,browse) && !browse[0].empty() ? 0 : 1;
        return ParseSearch(body,rows) && !rows.empty() ? 0 : 1;
    }
    assert(SearchTerm(" a b \n")=="a b" && SearchTerm("a\tb").empty());
    assert(SearchTerm(std::string(MaxQueryBytes+1,'x')).empty());
    assert(DisplayPrice("JPY",55000)=="JPY 550" && DisplayPrice("GBP",105)=="GBP 1.05");
    assert(DisplayPrice("bad",300).empty() && DisplayPrice("USD",0).empty());
    Browse browse;
    assert(ParseBrowse(fixture::feed,browse) && browse[0].size()==1 && browse[0][0].name=="A & B");
    assert(!ParseBrowse("{}",browse) && !ParseBrowse(std::string(MaxDocument+1,' '),browse));
    std::vector<Item> rows;
    assert(ParseSearch(fixture::search,rows) && rows.size()==1 && rows[0].price=="JPY 99");
    assert(ParseSearch(R"({"total":0,"items":[]})",rows) && rows.empty());
    assert(!ParseSearch(R"({"message":"temporarily unavailable"})",rows));
    Request(Feed::NewReleases);
    fixture::AwaitCount(1);
    Request(Feed::TopSellers);
    assert(Snapshot()->feed==Feed::TopSellers && !Contains(2)); // changed tab before the reply
    fixture::Reply(200,fixture::feed);
    auto top=Wait(false);
    assert(!top->failed && top->items.size()==1 && Contains(2) && !Contains(1));
    Request(Feed::NewReleases);
    assert(!Snapshot()->loading && Contains(1) && !Contains(2));
    Request(Feed::Search,"a b");
    fixture::AwaitCount(2);
    assert(fixture::requested.back().find("term=a%20b&")!=std::string::npos);
    Request(Feed::Search,"second");
    assert(Snapshot()->query=="second" && Snapshot()->items.empty());
    fixture::Reply(200,fixture::search);
    fixture::AwaitCount(3);
    assert(Snapshot()->loading && !Contains(9)); // a stale response did not replace the current search
    fixture::Reply(200,fixture::search);
    assert(Wait(false)->query=="second" && Contains(9));
    Request(Feed::Search,"   ");
    assert(!Snapshot()->loading && !Contains(9));
    Request(Feed::Deals,{},true);
    fixture::AwaitCount(4);
    fixture::Reply(503,{});
    assert(Wait(false,true)->failed);
    assert(fixture::file.find("unused")==std::string::npos && fixture::file.find("second")==std::string::npos);
    // Simulate the next launch without an internet connection.
    {
        auto& st=State();
        std::lock_guard lock(st.mutex);
        st.page.reset(); st.haveBrowse=st.triedDisk=false; st.browseAt=0;
    }
    Request(Feed::NewReleases);
    fixture::AwaitCount(5);
    assert(Wait(true,true)->items[0].name=="A & B");
    fixture::Reply(503,{});
    assert(Wait(false,true)->failed && Contains(1));
    std::cout << "Steam catalog feed, search, offline cache and stale reply tests passed.\n";
}
