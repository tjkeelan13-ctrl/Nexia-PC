// Include after gh_repo. Mutations reread under a shared writer lock, then
// publish the in-memory list only after the atomic replacement succeeds.
#pragma once
#include "gh_store_wishlist.h"
#include <ctime>
#include <mutex>

namespace ghwish {
inline std::string EncodePrice(const Price& p)
{
    if (!p.Known()) return "null";
    return "[\"" + p.country + "\",\"" + p.currency + "\"," + std::to_string(p.cents) + "]";
}
inline std::string Encode(const std::vector<Entry>& rows)
{
    std::string out="{\"schema\":\"nexia.wishlist/1\",\"items\":[";
    for (const auto& e:rows) {
        if (out.back()!= '[') out+=',';
        out+="{\"app\":"+std::to_string(e.item.app)+",\"name\":\""+ghrepo::JsonEsc(e.item.name)+
            "\",\"image\":\""+ghrepo::JsonEsc(e.item.image)+"\",\"discount\":"+std::to_string(e.item.discount)+
            ",\"added\":"+std::to_string(e.addedAt)+",\"since\":"+std::to_string(e.firstObservedAt)+
            ",\"seen\":"+std::to_string(e.observedAt)+",\"first\":"+EncodePrice(e.first)+",\"last\":"+EncodePrice(e.last)+"}";
    }
    return out+"]}";
}

class Shelf {
    static inline std::mutex writer;
    std::wstring path;
    std::vector<Entry> rows;

    bool Load(std::vector<Entry>& latest) const
    {
        std::vector<uint8_t> bytes;
        if (!ghrepo::ReadFileAll(path,bytes,MaxFile)) {
            if (GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES) return false;
            const auto code=GetLastError();
            if (code!=ERROR_FILE_NOT_FOUND && code!=ERROR_PATH_NOT_FOUND) return false;
            latest.clear();
            return true;
        }
        if (bytes.empty()) return false;
        return Decode({reinterpret_cast<const char*>(bytes.data()),bytes.size()},latest);
    }

    template<class Change> Result Edit(Change change)
    {
        if (path.empty()) return Result::NoAccount;
        std::lock_guard lock(writer);
        std::vector<Entry> latest;
        if (!Load(latest)) return Result::Unavailable;
        const auto stamp=std::time(nullptr);
        if (stamp<=0) return Result::Unavailable;
        const Result result=change(latest,static_cast<uint64_t>(stamp));
        if (result==Result::Added || result==Result::Removed || result==Result::Updated) {
            const auto data=Encode(latest);
            if (data.size()>MaxFile || !ghrepo::WriteFileAtomic(path,data)) return Result::Unavailable;
        }
        rows=std::move(latest);
        return result;
    }
public:
    // The caller supplies the current Steam provider's account() result.
    // Sign-out and failed identity resolution clear the old account first.
    bool SelectAccount(std::wstring_view authenticatedAccount)
    {
        path.clear(); rows.clear();
        if (authenticatedAccount.empty() || authenticatedAccount.size()>=128 ||
            std::any_of(authenticatedAccount.begin(),authenticatedAccount.end(),[](wchar_t c){return c<32 || c==127;})) return false;
        auto name=ghrepo::Narrow(std::wstring(authenticatedAccount));
        if (name.empty()) return false;
        for (char& c:name) if (c>='A' && c<='Z') c=static_cast<char>(c-'A'+'a');
        const auto key=ghrepo::Sha256Hex(name.data(),name.size());
        if (key.size()!=64) return false;
        path=std::wstring(kLocalState)+L"nexia_wishlist_"+std::wstring(key.begin(),key.end())+L".json";
        std::lock_guard lock(writer);
        return Load(rows);
    }
    const std::vector<Entry>& Rows() const { return rows; }
    bool Has(uint32_t app) const {
        return std::any_of(rows.begin(),rows.end(),[app](const Entry& e){return e.item.app==app;});
    }
    Result Toggle(const ghcatalog::Item& card,const std::string& country,bool fresh)
    {
        if (!card.app || card.name.empty() || card.name.size()>180) return Result::Unavailable;
        return Edit([&](std::vector<Entry>& latest,uint64_t now) {
            auto hit=std::find_if(latest.begin(),latest.end(),[&](const Entry& e){return e.item.app==card.app;});
            if (hit!=latest.end()) { latest.erase(hit); return Result::Removed; }
            if (latest.size()>=Limit) return Result::Full;
            Entry e;
            e.item.app=card.app;
            e.item.name=ghstore::Plain(card.name,180);
            if (e.item.name.empty()) return Result::Unavailable;
            e.item.image=ghart::CatalogImageUrl(card.app,card.image);
            e.addedAt=now;
            if (fresh) Record(e,card,country,now);
            latest.push_back(std::move(e));
            return Result::Added;
        });
    }
    Result Observe(const std::vector<ghcatalog::Item>& offers,const std::string& country)
    {
        if (!Code(country,2) || offers.size()>Limit) return Result::Unavailable;
        if (rows.empty() || offers.empty()) return path.empty() ? Result::NoAccount : Result::Unchanged;
        return Edit([&](std::vector<Entry>& latest,uint64_t now) {
            bool changed=false;
            for (auto& e:latest) {
                auto hit=std::find_if(offers.begin(),offers.end(),[&](const auto& offer){return offer.app==e.item.app;});
                if (hit!=offers.end() && Record(e,*hit,country,now)) changed=true;
            }
            return changed ? Result::Updated : Result::Unchanged;
        });
    }
};

// Run on the Store worker on explicit refresh. A failed batch stops further
// requests; prices already confirmed in earlier batches remain usable.
inline bool FetchPrices(const std::vector<ghcatalog::Item>& wanted,const std::string& country,
                        std::vector<ghcatalog::Item>& output)
{
    output.clear();
    if (!Code(country,2) || wanted.size()>Limit) return false;
    constexpr size_t batchSize=50;
    std::span<const ghcatalog::Item> rest(wanted);
    while (!rest.empty()) {
        const auto batch=rest.first((std::min)(rest.size(),batchSize));
        std::string ids;
        for (const auto& item:batch) {
            if (!item.app) return false;
            if (!ids.empty()) ids+=',';
            ids+=std::to_string(item.app);
        }
        const auto url="https://store.steampowered.com/api/appdetails?filters=price_overview&l=english&cc="+country+"&appids="+ids;
        DWORD status{};
        std::string body,why;
        if (!ghrepo::HttpRequest(L"GET",url,{}, {},MaxFile,&body,&status,why) || status!=200 ||
            !ParsePrices(body,batch,output)) return false;
        rest=rest.subspan(batch.size());
    }
    return true;
}
} // namespace ghwish
