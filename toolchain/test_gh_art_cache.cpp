#include "gh_art_cache.h"
#include <cassert>
#include <iostream>

int main()
{
    ghart::LibraryAccess scope{{70,4000},{322170}};
    assert(scope.Fetch(322170) && scope.Fetch(70) && !scope.Fetch(0) && !scope.Fetch(620));
    scope.owned.clear();
    assert(scope.Fetch(322170) && !scope.Fetch(70));
    assert(ghart::SteamPublicAppId("  322170\r\n") == 322170);
    assert(ghart::SteamPublicAppId("\xef\xbb\xbf" "70\n") == 70);
    for (auto s : {"","app_322170","0","-2","70other","4294967296","+4","70 42"})
        assert(ghart::SteamPublicAppId(s) == 0);
    const std::string base = "https://shared.steamstatic.com/store_item_assets/steam/apps/70/";
    assert(ghart::CatalogImageUrl(70,"https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/70/hash/capsule_616x353.jpg?t=12") ==
           base + "hash/capsule_616x353.jpg");
    assert(ghart::CatalogImageUrl(70,"https://cdn.cloudflare.steamstatic.com/steam/apps/70/header.jpg") == base + "header.jpg");
    for (auto url : {"https://invalid.test/steam/apps/70/h.jpg",
                     "https://shared.steamstatic.com/steam/apps/71/h.jpg",
                     "https://shared.steamstatic.com/steam/apps/70/../71/h.jpg",
                     "https://shared.steamstatic.com/steam/apps/70/%2e%2e/h.jpg",
                     "https://shared.steamstatic.com/steam/apps/70/page.html",
                     "http://shared.steamstatic.com/steam/apps/70/t.jpg"})
        assert(ghart::CatalogImageUrl(70,url) == base + "header.jpg");
    assert(ghart::CatalogImageUrl(0,base).empty());
    const std::vector<uint32_t> owned{0,10,20,10,30,50}, local{30,40,0,30};
    assert((ghart::PrefetchOrder(owned,local) == std::vector<uint32_t>{30,40,10,20,50}));
    std::vector<uint32_t> library;
    for (uint32_t app=1; app<=10000; ++app) library.push_back(app);
    const auto all = ghart::PrefetchOrder(library,{9999,70,70});
    assert(all.size() == library.size() && all[0] == 9999 && all[1] == 70 && all.back() == 10000);
    assert(ghart::PrefetchOrder({},{}).empty());
    assert(ghart::MissingAsset("HTTP 404 https://example.test") && ghart::MissingAsset("HTTP 410 ..."));
    for (auto s : {"HTTP 401 ...","HTTP 403 ...","HTTP 429 ...","HTTP 500 ...","timeout","HTTP 4041"})
        assert(!ghart::MissingAsset(s));
    auto record = [](const std::string& fields) {
        return std::string(R"({"response":{"store_items":[{"appid":70,"success":1,"assets":{"asset_url_format":"steam/apps/70/${FILENAME}?t=10")")
               + fields + "}}]}}";
    };
    bool absent = false;
    assert(ghart::StoreAssetPath(70,record(R"(,"header":"abcd/header.jpg")"),true,absent) ==
           "steam/apps/70/abcd/header.jpg?t=10" && !absent);
    assert(ghart::StoreAssetPath(70,record(R"(,"library_hero":"hero.jpg","header":"header.jpg")"),true,absent) ==
           "steam/apps/70/hero.jpg?t=10" && !absent);
    assert(ghart::StoreAssetPath(70,record(R"(,"library_capsule":"hash/portrait.png")"),false,absent) ==
           "steam/apps/70/hash/portrait.png?t=10");
    assert(ghart::StoreAssetPath(70,record(""),false,absent).empty() && absent);
    assert(ghart::StoreAssetPath(71,record(""),false,absent).empty() && !absent);
    assert(ghart::StoreAssetPath(70,"{}",false,absent).empty() && !absent);
    for (auto name : {"../ref.jpg","/external.jpg","https://example.test/anything","#fragment","bad?x=1"}) {
        auto input = record(std::string(",\"header\":\"") + name + "\"");
        assert(ghart::StoreAssetPath(70,input,true,absent).empty() && !absent);
    }
    std::cout << "Public Steam media scope, complete offline archive order and artwork resolution passed\n";
}
