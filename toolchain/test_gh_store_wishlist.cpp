// The real shelf and batched price transport against synthetic local files
// and public API replies. No Steam credentials, accounts or calls are needed.
#include "gh_store_wishlist.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using DWORD=unsigned long;
constexpr DWORD INVALID_FILE_ATTRIBUTES=~DWORD{}, ERROR_FILE_NOT_FOUND=2, ERROR_PATH_NOT_FOUND=3;
constexpr auto kLocalState=L"fixture/";
namespace fixture {
std::map<std::wstring,std::string> files;
bool failWrites=false;
unsigned calls=0;
bool failSecond=false;
}
static DWORD GetFileAttributesW(const wchar_t* p) { return fixture::files.contains(p) ? 0 : INVALID_FILE_ATTRIBUTES; }
static DWORD GetLastError() { return ERROR_FILE_NOT_FOUND; }
namespace ghrepo {
std::string Narrow(const std::wstring& name) { return {name.begin(),name.end()}; }
std::string Sha256Hex(const void* bytes,size_t n) {
    const std::string name(static_cast<const char*>(bytes),n);
    assert(name=="alpha" || name=="beta");
    return std::string(64,name=="alpha" ? 'a' : 'b');
}
std::string JsonEsc(const std::string& s) {
    std::string out;
    for (char c:s) { if (c=='"' || c=='\\') out+='\\'; out+=c; }
    return out;
}
bool ReadFileAll(const std::wstring& path,std::vector<uint8_t>& out,size_t limit) {
    const auto it=fixture::files.find(path);
    if (it==fixture::files.end() || it->second.size()>limit) return false;
    out.assign(it->second.begin(),it->second.end()); return true;
}
bool WriteFileAtomic(const std::wstring& path,const std::string& data) {
    if (fixture::failWrites) return false;
    fixture::files[path]=data; return true;
}
bool HttpRequest(const wchar_t* verb,const std::string& url,const std::wstring& headers,const std::string& body,
                 size_t limit,std::string* out,DWORD* status,std::string&) {
    assert(std::wstring(verb)==L"GET" && headers.empty() && body.empty() && limit==ghwish::MaxFile);
    assert(url.starts_with("https://store.steampowered.com/api/appdetails?filters=price_overview&l=english&cc=US&appids="));
    ++fixture::calls;
    if (fixture::failSecond && fixture::calls==2) { *status=429; return true; }
    *status=200;
    auto ids=url.substr(url.rfind('=')+1);
    *out="{";
    for (size_t pos=0;pos<ids.size();) {
        const auto end=ids.find(',',pos);
        auto id=ids.substr(pos,end-pos);
        if (pos) *out+=',';
        *out+="\""+id+"\":{\"success\":true,\"data\":";
        // A free/unpriced game's empty array cannot confirm a new zero price.
        *out+=id=="2" ? "[]}" : R"({"price_overview":{"currency":"USD","final":990,"discount_percent":10}}})";
        if (end==ids.npos) break;
        pos=end+1;
    }
    *out+='}'; return true;
}
}
#include "gh_store_wishlist_io.h"

static ghcatalog::Item Card(uint32_t id,std::string price) {
    return {id,"Test \"game\" "+std::to_string(id),std::move(price),"https://foreign.invalid/?sensitive=drop",0};
}
int main() {
    using namespace ghwish;
    const auto original=Card(1,"USD 10");
    for (auto bad:{"", "USD 0", "USD 10.0001", "USD -99.00", "USD 99e4", "USD 99999999999999", "EUR 05.40",
                   "USD 1.0", "USD 01", "Free to play", "$9.99"})
        assert(!ReadPrice(bad,"US").Known());
    assert(ReadPrice("USD 0.01","US").cents==1 && ReadPrice("USD 1000000000","US").cents==MaxCents);
    assert(!ReadPrice("USD 1000000000.01","US").Known() && !ReadPrice("USD 10","us").Known());
    Entry quote;
    quote.item.app=1;
    assert(Record(quote,original,"US",200) && quote.firstObservedAt==200 && !quote.Dropped());
    assert(!Record(quote,Card(1,"USD 4"),"US",198));
    assert(Record(quote,Card(1,"USD 4.99"),"US",201) && quote.Dropped() && quote.first.cents==1000);
    assert(Record(quote,Card(1,"Free"),"US",202) && quote.Dropped() && quote.last.cents==0);
    assert(Record(quote,Card(1,"USD 11"),"US",203) && !quote.Dropped() && quote.firstObservedAt==200);
    assert(Record(quote,Card(1,"CAD 7"),"US",204) && !quote.Dropped() && quote.firstObservedAt==204);
    assert(Record(quote,Card(1,"CAD 5"),"CA",205) && !quote.Dropped() && quote.firstObservedAt==205);
    assert(!Record(quote,Card(2,"Free"),"CA",206) && !Record(quote,Card(1,""),"CA",206));

    Shelf shelf;
    assert(shelf.Toggle(original,"US",true)==Result::NoAccount);
    assert(shelf.SelectAccount(L"Alpha"));
    assert(shelf.Toggle(original,"US",true)==Result::Added);
    assert(shelf.Observe({Card(1,"USD 8")},"US")==Result::Updated && shelf.Rows()[0].Dropped());
    assert(shelf.Has(1) && shelf.Rows()[0].last.cents==800);
    const auto key=fixture::files.begin()->first;
    assert(key.find(L"Alpha")==key.npos && fixture::files[key].find("sensitive")==std::string::npos);
    Shelf other;
    assert(other.SelectAccount(L"alpha") && other.Rows()[0].Dropped());
    assert(other.Toggle(Card(2,"GBP 20"),"GB",false)==Result::Added && !other.Rows().back().last.Known());
    // A different, previously loaded view merges with the latest disk version.
    assert(shelf.Toggle(Card(3,""),"US",true)==Result::Added && shelf.Has(2));
    assert(shelf.SelectAccount(L"beta") && shelf.Rows().empty());
    assert(shelf.Toggle(Card(9,"Free"),"GB",true)==Result::Added && !shelf.Has(1));
    assert(!shelf.SelectAccount(L"") && shelf.Rows().empty());
    assert(shelf.SelectAccount(L"alpha") && shelf.Has(1) && !shelf.Has(9));
    fixture::failWrites=true;
    assert(shelf.Toggle(original,"US",true)==Result::Unavailable && shelf.Has(1));
    fixture::failWrites=false;
    assert(shelf.Toggle(original,"US",true)==Result::Removed && !shelf.Has(1));
    fixture::files[key]="malformed";
    assert(!shelf.SelectAccount(L"alpha") && shelf.Rows().empty());
    assert(shelf.Toggle(original,"US",true)==Result::Unavailable && fixture::files[key]=="malformed");
    fixture::files.erase(key);
    assert(shelf.SelectAccount(L"alpha"));
    for (unsigned id=1;id<=Limit;++id) assert(shelf.Toggle(Card(id,""),"US",false)==Result::Added);
    assert(shelf.Toggle(Card(Limit+1,"Free"),"US",true)==Result::Full && shelf.Rows().size()==Limit);

    std::vector<ghcatalog::Item> wanted, prices;
    for (unsigned id=1;id<=101;++id) wanted.push_back(Card(id,"USD 18"));
    assert(FetchPrices(wanted,"US",prices) && fixture::calls==3 && prices.size()==100);
    assert(prices.front().app==1 && prices.front().price=="USD 9.90" && prices[1].app==3);
    fixture::calls=0; fixture::failSecond=true;
    assert(!FetchPrices(wanted,"US",prices) && fixture::calls==2 && prices.size()==49);
    assert(!FetchPrices(wanted,"U&",prices) && prices.empty());
    assert(!ParsePrices(R"({"2":{"success":true,"data":{}}})",std::span(wanted).first(2),prices) && prices.empty());
    assert(ParsePrices(R"({"1":{"success":true,"data":{"price_overview":{"currency":"USD","final":0}}}})",
                       std::span(wanted).first(1),prices));
    assert(prices.size()==1 && prices[0].price=="Free");
    std::puts("Account-local wishlist, atomic updates, bounded regional observations and batched price refresh passed.");
}
