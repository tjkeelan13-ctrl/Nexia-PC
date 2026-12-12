// Prices originate from a public Steam response; saving a card does not add a license.
#pragma once
#include "gh_art_cache.h"
#include "gh_store_catalog.h"
#include <charconv>
#include <span>

namespace ghwish {
constexpr size_t Limit = 128;
constexpr int64_t MaxCents = 100000000000LL;
constexpr size_t MaxFile = 256 * 1024;
enum class Result { Added, Removed, Updated, Unchanged, Full, NoAccount, Unavailable };

inline bool Code(std::string_view code, size_t length)
{
    return code.size() == length && std::all_of(code.begin(), code.end(),
        [](char c) { return c >= 'A' && c <= 'Z'; });
}

struct Price {
    int64_t cents = -1;
    std::string currency, country;
    bool Known() const { return cents >= 0; }
    bool Comparable(const Price& other) const {
        return Known() && other.Known() && country == other.country &&
            (currency == other.currency || (currency.empty() && cents == 0) ||
             (other.currency.empty() && other.cents == 0));
    }
};

struct Entry {
    ghcatalog::Item item;
    Price first, last;
    uint64_t addedAt{}, firstObservedAt{}, observedAt{};
    bool Dropped() const { return first.Comparable(last) && last.cents < first.cents; }
};

// Both catalog endpoints produce the canonical DisplayPrice form. Check by round trip,
// so a malformed/localized text field never becomes a zero or a supposed discount.
inline Price ReadPrice(std::string_view label, const std::string& country)
{
    if (!Code(country,2)) return {};
    if (label == "Free") return {0,{},country};
    if (label.size() < 5 || label.size() > 32 || label[3] != ' ' || !Code(label.substr(0,3),3)) return {};
    auto number = label.substr(4);
    const auto dot = number.find('.');
    const auto whole = number.substr(0,dot);
    int64_t units{};
    const auto parsed = std::from_chars(whole.data(),whole.data()+whole.size(),units);
    if (parsed.ec != std::errc{} || parsed.ptr != whole.data()+whole.size() || units < 0 || units > MaxCents/100) return {};
    int fraction = 0;
    if (dot != number.npos) {
        auto digits = number.substr(dot+1);
        if (digits.size()!=2 || digits[0]<'0' || digits[0]>'9' || digits[1]<'0' || digits[1]>'9') return {};
        fraction = 10*(digits[0]-'0')+(digits[1]-'0');
    }
    const auto cents = units*100+fraction;
    std::string currency(label.substr(0,3));
    if (!cents || ghcatalog::DisplayPrice(currency,cents)!=label) return {};
    return {cents,std::move(currency),country};
}

inline bool Record(Entry& entry, const ghcatalog::Item& offer, const std::string& country, uint64_t now)
{
    Price price = ReadPrice(offer.price,country);
    if (entry.item.app != offer.app || !price.Known() || !now || now < entry.observedAt) return false;
    const int discount = std::clamp(offer.discount,0,100);
    if (entry.last.currency==price.currency && entry.last.country==price.country &&
        entry.last.cents==price.cents && entry.observedAt==now && entry.item.discount==discount) return false;
    if (!entry.first.Comparable(price)) {
        entry.first = price;
        entry.firstObservedAt = now;
    }
    entry.last = std::move(price);
    entry.observedAt = now;
    entry.item.price = offer.price;
    entry.item.discount = discount;
    return true;
}

inline bool DecodePrice(const ghjson::Value* value, Price& out)
{
    if (!value) return false;
    if (value->isNull()) { out = {}; return true; }
    if (!value->isArr() || value->arr.size()!=3) return false;
    Price p{ghstore::Number(&value->arr[2]),std::string(ghstore::String(&value->arr[1])),
            std::string(ghstore::String(&value->arr[0]))};
    if (!value->arr[1].isStr() || !Code(p.country,2) || p.cents<0 || p.cents>MaxCents ||
        !(Code(p.currency,3) || (p.cents==0 && p.currency.empty()))) return false;
    out = std::move(p);
    return true;
}

inline bool Decode(std::string_view data, std::vector<Entry>& out)
{
    ghjson::Value root;
    std::string error;
    if (data.empty() || data.size()>MaxFile || !ghjson::Parse(data.data(),data.size(),root,error) ||
        ghstore::String(root.get("schema"))!="nexia.wishlist/1") return false;
    const auto* items = root.get("items");
    if (!items || !items->isArr() || items->arr.size()>Limit) return false;
    std::vector<Entry> rows;
    for (const auto& r:items->arr) {
        Entry e;
        auto app=ghstore::Number(r.get("app")), discount=ghstore::Number(r.get("discount"));
        auto name=ghstore::String(r.get("name")), image=ghstore::String(r.get("image"));
        auto added=ghstore::Number(r.get("added")), since=ghstore::Number(r.get("since")), seen=ghstore::Number(r.get("seen"));
        if (app<=0 || app>UINT32_MAX || name.empty() || name.size()>180 || image.size()>512 ||
            discount<0 || discount>100 || added<=0 || since<0 || seen<since ||
            !DecodePrice(r.get("first"),e.first) || !DecodePrice(r.get("last"),e.last) ||
            e.first.Known()!=(since!=0) || e.last.Known()!=(seen!=0) || e.first.Known()!=e.last.Known() ||
            (e.first.Known() && !e.first.Comparable(e.last)) ||
            std::any_of(rows.begin(),rows.end(),[app](const Entry& entry){return entry.item.app==app;})) return false;
        e.item.app=static_cast<uint32_t>(app);
        e.item.name=ghstore::Plain(name,180);
        if (e.item.name.empty()) return false;
        e.item.image=ghart::CatalogImageUrl(e.item.app,image);
        e.item.discount=static_cast<int>(discount);
        if (e.last.Known()) e.item.price=e.last.cents ? ghcatalog::DisplayPrice(e.last.currency,e.last.cents) : "Free";
        e.addedAt=added; e.firstObservedAt=since; e.observedAt=seen;
        rows.push_back(std::move(e));
    }
    out=std::move(rows);
    return true;
}

// The multi-app API omits price_overview for games without a price in this
// market. Only explicit priced offers produce an observation.
inline bool ParsePrices(std::string_view doc, std::span<const ghcatalog::Item> wanted,
                        std::vector<ghcatalog::Item>& out)
{
    ghjson::Value root;
    std::string error;
    if (doc.empty() || doc.size()>MaxFile || !ghjson::Parse(doc.data(),doc.size(),root,error) || !root.isObj()) return false;
    std::vector<ghcatalog::Item> parsed;
    for (const auto& ref:wanted) {
        const auto* r=root.get(std::to_string(ref.app).c_str());
        const auto* ok=ghstore::Get(r,"success");
        if (!ok || !ok->isBool()) return false;
        if (!ok->b) continue;
        const auto* offer=ghstore::Get(ghstore::Get(r,"data"),"price_overview");
        if (!offer || !offer->isObj()) continue;
        const auto currency=ghstore::String(offer->get("currency"));
        const auto cents=ghstore::Number(offer->get("final"));
        if (!Code(currency,3) || cents<0 || cents>MaxCents) continue;
        auto copy=ref;
        copy.price=cents ? ghcatalog::DisplayPrice(currency,cents) : "Free";
        const auto discount=ghstore::Number(offer->get("discount_percent"));
        copy.discount=discount>0 && discount<=100 ? static_cast<int>(discount) : 0;
        parsed.push_back(std::move(copy));
    }
    out.insert(out.end(),parsed.begin(),parsed.end());
    return true;
}
} // namespace ghwish
