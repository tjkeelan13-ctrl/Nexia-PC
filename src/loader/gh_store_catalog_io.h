// Include after gh_repo and gh_art. Browsing never starts an account session.
#pragma once
#include "gh_store_catalog.h"
#include <memory>
#include <mutex>
#include <thread>

namespace ghcatalog {
struct Reader {
    std::mutex mutex;
    std::shared_ptr<const Page> page;
    Browse browse;
    std::vector<uint32_t> visibleExtras;
    std::vector<Item> search;
    std::string searchTerm;
    ULONGLONG browseAt{}, searchAt{}, failedAt{};
    bool haveBrowse{}, fromDisk{}, triedDisk{}, pending{}, running{};
    uint64_t generation{};
};
inline Reader& State() { static auto* reader = new Reader; return *reader; }
inline std::string Country()
{
    wchar_t code[3]{};
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT,LOCALE_SISO3166CTRYNAME,code,3) == 3 &&
        code[0] >= L'A' && code[0] <= L'Z' && code[1] >= L'A' && code[1] <= L'Z')
        return {static_cast<char>(code[0]),static_cast<char>(code[1])};
    return "US";
}
inline std::wstring CachePath(const std::string& country)
{
    return std::wstring(kLocalState) + L"nexia_steam_catalog_" + std::wstring(country.begin(),country.end()) + L".json";
}
// Retain just the public fields used by the tiles. Queries and search results
// stay in memory. Store a small versioned record even when the service adds fields.
inline std::string EncodeBrowse(const Browse& browse)
{
    std::string out = "{\"schema\":\"nexia.store-catalog/1\",\"feeds\":[";
    for (size_t i=0; i<browse.size(); ++i) {
        if (i) out += ',';
        out += '[';
        for (size_t j=0; j<browse[i].size(); ++j) {
            const auto& item = browse[i][j];
            if (j) out += ',';
            out += "{\"app\":" + std::to_string(item.app) + ",\"name\":\"" + ghrepo::JsonEsc(item.name) +
                "\",\"price\":\"" + ghrepo::JsonEsc(item.price) + "\",\"image\":\"" + ghrepo::JsonEsc(item.image) +
                "\",\"discount\":" + std::to_string(item.discount) + "}";
        }
        out += ']';
    }
    return out + "]}";
}
inline bool ReadBrowse(const std::wstring& path, Browse& browse)
{
    std::vector<uint8_t> data;
    ghjson::Value root;
    std::string why;
    if (!ghrepo::ReadFileAll(path,data,MaxDocument) || data.empty() ||
        !ghjson::Parse(reinterpret_cast<const char*>(data.data()),data.size(),root,why) ||
        ghstore::String(root.get("schema")) != "nexia.store-catalog/1") return false;
    auto* feeds=root.get("feeds");
    if (!feeds || !feeds->isArr() || feeds->arr.size() != browse.size()) return false;
    Browse parsed;
    for (size_t i=0; i<parsed.size(); ++i) {
        const auto& feed=feeds->arr[i];
        if (!feed.isArr() || feed.arr.size()>MaxItems) return false;
        for (const auto& entry:feed.arr) {
            const auto id=ghstore::Number(entry.get("app"));
            const auto discount=ghstore::Number(entry.get("discount"));
            const auto name=ghstore::String(entry.get("name")), image=ghstore::String(entry.get("image"));
            const auto price=ghstore::String(entry.get("price"));
            if (id<=0 || id>UINT32_MAX || discount<0 || discount>100 || name.empty() || name.size()>180 ||
                image.size()>512 || price.size()>32) return false;
            parsed[i].push_back({static_cast<uint32_t>(id),ghstore::Plain(name,180),ghstore::Plain(price,32),
                                 std::string(image),static_cast<int>(discount)});
        }
    }
    browse=std::move(parsed);
    return true;
}
inline void Publish(Reader& st, Feed feed, const std::string& query, bool loading, bool failed)
{
    auto page = std::make_shared<Page>();
    page->feed=feed;
    page->query=query;
    page->loading=loading;
    page->failed=failed;
    if (feed==Feed::Search) {
        if (!query.empty() && st.searchTerm==query) {
            page->items=st.search;
            page->cached=failed;
        }
    } else if (st.haveBrowse) {
        page->items=st.browse[static_cast<size_t>(feed)];
        page->cached=st.fromDisk || failed;
    }
    st.page=std::move(page);
}
inline void Run()
{
    auto& st=State();
    const std::string country=Country();
    const auto path=CachePath(country);
    for (;;) {
        Feed feed;
        std::string query;
        uint64_t generation;
        bool readDisk;
        {
            std::lock_guard lock(st.mutex);
            if (!st.pending) { st.running=false; return; }
            st.pending=false;
            feed=st.page->feed;
            query=st.page->query;
            generation=st.generation;
            readDisk=feed!=Feed::Search && !st.triedDisk;
            if (readDisk) st.triedDisk=true;
        }
        Browse browse;
        std::vector<Item> search;
        bool good=false;
        try {
            if (readDisk && ReadBrowse(path,browse)) {
                std::lock_guard lock(st.mutex);
                st.browse=std::move(browse);
                st.haveBrowse=st.fromDisk=true;
                if (st.page->feed!=Feed::Search) Publish(st,st.page->feed,{},true,false);
            }
            const std::string url = std::string("https://store.steampowered.com/api/") +
                (feed==Feed::Search ? "storesearch/?term="+ghart::UrlEncode(query)+"&" : "featuredcategories/?") +
                "l=english&cc="+country;
            std::string doc, why;
            DWORD status=0;
            if (ghrepo::HttpRequest(L"GET",url,{}, {},MaxDocument,&doc,&status,why) && status==200)
                good = feed==Feed::Search ? ParseSearch(doc,search) : ParseBrowse(doc,browse);
            if (good && feed!=Feed::Search) ghrepo::WriteFileAtomic(path,EncodeBrowse(browse));
        } catch (...) { /* Keep the last public browse feed on service and cache failures. */ }
        std::lock_guard lock(st.mutex);
        const auto now=GetTickCount64();
        if (good && feed!=Feed::Search) {
            st.browse=std::move(browse);
            st.haveBrowse=true;
            st.fromDisk=false;
            st.browseAt=now;
        } else if (good && generation==st.generation) {
            st.searchTerm=query;
            st.search=std::move(search);
            st.searchAt=now;
        }
        if (generation==st.generation || (feed!=Feed::Search && st.page->feed!=Feed::Search)) {
            st.pending=false; // One browse response covers all three tabs.
            st.failedAt=good ? 0 : now;
            Publish(st,st.page->feed,st.page->query,false,!good);
        }
    }
}

inline void Request(Feed feed, std::string query={}, bool force=false)
{
    query=feed==Feed::Search ? SearchTerm(query) : std::string{};
    auto& st=State();
    std::lock_guard lock(st.mutex);
    const auto now=GetTickCount64();
    const bool empty = feed==Feed::Search && query.empty();
    const bool fresh = feed==Feed::Search ? st.searchAt && st.searchTerm==query && now-st.searchAt<60000 :
        st.browseAt && now-st.browseAt<15*60000;
    if (st.page && st.page->feed==feed && st.page->query==query &&
        (st.page->loading || (!force && (empty || fresh || (st.page->failed && now-st.failedAt<30000))))) return;
    ++st.generation;
    st.pending=!empty && (force || !fresh);
    Publish(st,feed,query,st.pending,false);
    if (!st.pending || st.running) return;
    st.running=true;
    try { std::thread(Run).detach(); }
    catch (...) {
        st.pending=st.running=false;
        st.failedAt=now;
        Publish(st,feed,query,false,true);
    }
}
inline std::shared_ptr<const Page> Snapshot()
{
    auto& st=State();
    std::lock_guard lock(st.mutex);
    return st.page;
}
// Visible wishlist and recommendation cards may request public metadata. This
// list never enters the owned-library, transfer or authorization paths.
inline void SetVisibleExtras(std::vector<uint32_t> apps) {
    std::lock_guard lock(State().mutex);
    State().visibleExtras=std::move(apps);
}
inline bool Contains(uint32_t app) {
    auto& st=State();
    std::lock_guard lock(st.mutex);
    return app && ((st.page && Includes(*st.page,app)) ||
        std::find(st.visibleExtras.begin(),st.visibleExtras.end(),app)!=st.visibleExtras.end());
}
} // namespace ghcatalog
