#include "gh_store_discover.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>

static std::string Input(const char* path) {
    std::ifstream in(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
int main(int argc,char** argv) {
    struct Row { enum Kind{kLaunch,kAcquire,kPlaceholder}; Kind kind;std::wstring guest,display;uint32_t app; };
    const std::vector<Row> library={{Row::kAcquire,L"",L"test",100},{Row::kLaunch,L"A",L"test",100},
        {Row::kLaunch,L"B",L"test",0},{Row::kLaunch,L"C",L"test",0},{Row::kAcquire,L"",L"test",105},
        {Row::kAcquire,L"",L"test",99},{Row::kPlaceholder,L"",L"test",0},{Row::kLaunch,L"",L"test",9}};
    assert((ghdiscover::LibrarySearch(library,{100,105},[](const std::wstring& n){return n==L"test";})==
        std::vector<size_t>{1,2,3,4}));
    ghdiscover::CheckoutReturn gate;
    gate.Activity(false);gate.Activity(true);assert(!gate.Take(true));
    gate.Start();assert(!gate.Take(true));gate.Activity(true);assert(!gate.Take(true));
    gate.Activity(false);gate.Activity(false);assert(!gate.Take(true));
    gate.Activity(true);assert(!gate.Take(false));assert(gate.Take(true));assert(!gate.Take(true));
    gate.Start();gate.Activity(false);gate.Start();gate.Activity(true);assert(!gate.Take(true));
    const std::string attrs="<a class=\"similar_grid_capsule\" data-ds-appid=\"";
    const auto raw=attrs+"12\">"+attrs+"4294967296\">"+attrs+"19x\">"+attrs+"0\">"+
        "<a data-ds-appid=\"888\">"+attrs+"46\">"+attrs+"12\">";
    assert((ghdiscover::Related(raw)==std::vector<uint32_t>{12,46}));
    auto ids=ghdiscover::Suggestions({{12,46,51},{12,99,23}},{12,51});
    assert((ids==std::vector<uint32_t>{46,99,23}));
    const std::string game=R"({"appid":46,"id":46,"success":1,"type":0,"item_type":0,"name":"<b>Workshop</b>","visible":true,"best_purchase_option":{"formatted_final_price":"$3.99","discount_pct":25}})";
    const auto doc=std::string(R"({"response":{"store_items":[)")+
        R"({"appid":99,"id":99,"success":1,"type":0,"item_type":0,"name":"Hidden","visible":false},)"+
        R"({"appid":23,"id":23,"success":1,"type":4,"item_type":0,"name":"An expansion","visible":true},)"+
        R"({"appid":80,"id":80,"success":1,"type":0,"item_type":0,"name":"Unrequested","visible":true},)"+game+"]}}";
    std::vector<ghcatalog::Item> rows;
    assert(ghdiscover::Metadata(doc,ids,rows) && rows.size()==1 && rows[0].app==46 && rows[0].name=="Workshop" &&
        rows[0].price=="$3.99" && rows[0].discount==25);
    if (argc==3) {
        auto actual=ghdiscover::Related(Input(argv[1]));assert(!actual.empty());
        std::vector<ghcatalog::Item> details;
        assert(ghdiscover::Metadata(Input(argv[2]),actual,details) && !details.empty());
        std::printf("Anonymous Steam returned %zu related app IDs and %zu requested visible games.\n",actual.size(),details.size());
    }
    std::puts("Checkout return lifecycle, recommendation ranking and public product eligibility passed.");
}
