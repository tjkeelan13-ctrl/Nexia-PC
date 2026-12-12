// Public recommendation parsing, local selection, and browser return policy.
#pragma once
#include "gh_store_catalog.h"
#include <charconv>
#include <unordered_set>

namespace ghdiscover {
constexpr size_t MaxRelatedDocument = 768*1024, MaxSuggestions=20;
struct CheckoutReturn {
    bool armed=false, left=false, returned=false;
    void Start() { armed=true; left=returned=false; }
    void Activity(bool foreground) {
        if (!armed) return;
        if (!foreground) left=true;
        else if (left) returned=true;
    }
    bool Take(bool opened) {
        if (!opened || !armed || !returned) return false;
        armed=false;
        return true;
    }
};
// Search the same eligible rows the launcher can open. Installed matches win over
// an owned copy of the same Steam game. Distinct local apps may have no Steam ID.
template<class Rows,class Match>
std::vector<size_t> LibrarySearch(const Rows& library,const std::unordered_set<uint32_t>& owned,Match matches) {
    using Row=typename Rows::value_type;
    std::vector<size_t> results;
    std::unordered_set<uint32_t> apps;
    for (auto kind:{Row::kLaunch,Row::kAcquire}) for (size_t i=0;i<library.size();++i) {
        const auto& it=library[i];
        if (it.kind!=kind || (kind==Row::kLaunch && it.guest.empty()) ||
            (kind==Row::kAcquire && !owned.count(it.app)) || !matches(it.display)) continue;
        if (it.app && !apps.insert(it.app).second) continue;
        results.push_back(i);
    }
    return results;
}
inline std::vector<uint32_t> Related(std::string_view html) {
    std::vector<uint32_t> ids;
    if (html.size()>MaxRelatedDocument) return ids;
    constexpr std::string_view marker="class=\"similar_grid_capsule\"", attr=" data-ds-appid=\"";
    size_t at=0;
    while ((at=html.find(marker,at))!=html.npos && ids.size()<48) {
        at+=marker.size();
        const auto end=html.find('>',at);
        if (end==html.npos) break;
        const auto tag=html.substr(at,end-at);
        const auto start=tag.find(attr);
        if (tag.size()>4096 || start==tag.npos) continue;
        const auto number=tag.substr(start+attr.size());
        const auto quote=number.find('"');
        uint32_t id=0;
        if (!quote || quote>10) continue;
        auto read=std::from_chars(number.data(),number.data()+quote,id);
        if (read.ec==std::errc{} && read.ptr==number.data()+quote && id &&
                std::find(ids.begin(),ids.end(),id)==ids.end()) ids.push_back(id);
    }
    return ids;
}
inline std::vector<uint32_t> Suggestions(const std::vector<std::vector<uint32_t>>& lists,
                                          const std::unordered_set<uint32_t>& owned) {
    std::vector<uint32_t> out;
    // Interleave Valve's rankings so each seed can contribute to the listing.
    for (size_t i=0;i<48 && out.size()<MaxSuggestions;++i) for (const auto& list:lists) {
        if (i>=list.size() || !list[i] || owned.count(list[i])) continue;
        if (std::find(out.begin(),out.end(),list[i])==out.end()) out.push_back(list[i]);
        if (out.size()==MaxSuggestions) break;
    }
    return out;
}
inline bool Metadata(const std::string& doc,const std::vector<uint32_t>& requested,std::vector<ghcatalog::Item>& rows) {
    ghjson::Value root;
    std::string error;
    if (doc.size()>ghcatalog::MaxDocument || !ghjson::Parse(doc.data(),doc.size(),root,error)) return false;
    const auto* list=ghstore::Get(root.get("response"),"store_items");
    if (!list || !list->isArr()) return false;
    for (auto app:requested) for (const auto& value:list->arr) {
        const auto* visible=value.get("visible");
        if (ghstore::Number(value.get("appid"))!=app || ghstore::Number(value.get("id"))!=app ||
            ghstore::Number(value.get("success"))!=1 || ghstore::Number(value.get("type"))!=0 ||
            ghstore::Number(value.get("item_type"))!=0 || !visible || !visible->isBool() || !visible->b) continue;
        ghcatalog::Item item;
        item.app=app; item.name=ghstore::Plain(ghstore::String(value.get("name")),180);
        if (item.name.empty()) continue;
        auto* offer=value.get("best_purchase_option");
        item.price=ghstore::Plain(ghstore::String(ghstore::Get(offer,"formatted_final_price")),32);
        if (auto* free=value.get("is_free");free && free->isBool() && free->b) item.price="Free";
        item.discount=int(std::clamp<int64_t>(ghstore::Number(ghstore::Get(offer,"discount_pct")),0,100));
        rows.push_back(std::move(item));
        break;
    }
    return true;
}
} // namespace ghdiscover
