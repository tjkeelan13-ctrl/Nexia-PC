// One bounded work queue for the current Store view. HTTP carries public app IDs only.
#pragma once
#include "gh_store_discover.h"
#include "gh_store_wishlist_io.h"

namespace ghdiscover {
struct Request {
    std::vector<uint32_t> seeds;
    std::unordered_set<uint32_t> owned;
    std::vector<ghcatalog::Item> wishlist;
    bool prices=false;
};
struct Result {
    std::vector<ghcatalog::Item> items;
    bool good=false;
};
struct Ticket {
    Request request;
    std::shared_ptr<const Result> result;
};
struct Reader {
    std::mutex mutex;
    std::shared_ptr<Ticket> pending;
    bool running=false;
};
inline Reader& State() { static auto* r=new Reader;return *r; }
inline bool ReadProducts(const Request& request,const std::string& country,std::vector<ghcatalog::Item>& products) {
    std::vector<std::vector<uint32_t>> similar;
    for (auto seed:request.seeds) {
        const auto url="https://store.steampowered.com/recommended/morelike/app/"+std::to_string(seed)+"/?l=english&cc="+country;
        std::string doc,why; DWORD status=0;
        if (ghrepo::HttpRequest(L"GET",url,{},{},MaxRelatedDocument,&doc,&status,why) && status==200) {
            auto ids=Related(doc);
            if (!ids.empty()) similar.push_back(std::move(ids));
        }
    }
    if (similar.empty()) return false;
    auto ids=Suggestions(similar,request.owned);
    if (ids.empty()) return true;
    std::string query="{\"ids\":[";
    for (size_t i=0;i<ids.size();++i) {
        if (i) query+=',';
        query+="{\"appid\":"+std::to_string(ids[i])+"}";
    }
    query+="],\"context\":{\"language\":\"english\",\"country_code\":\""+country+"\"},\"data_request\":{}}";
    return Metadata(ghstore::FetchDocument(std::string(ghart::kStoreApi)+ghart::UrlEncode(query)).body,ids,products);
}
inline void Run() {
    auto& st=State();
    for (;;) {
        std::shared_ptr<Ticket> ticket;
        {
            std::lock_guard guard(st.mutex);
            if (!st.pending) { st.running=false;return; }
            ticket=std::move(st.pending);
        }
        auto result=std::make_shared<Result>();
        try {
            const auto country=ghcatalog::Country();
            result->good=ticket->request.prices ? ghwish::FetchPrices(ticket->request.wishlist,country,result->items) :
                ReadProducts(ticket->request,country,result->items);
        } catch (...) {}
        std::lock_guard guard(st.mutex);
        ticket->result=std::move(result);
    }
}
inline std::shared_ptr<Ticket> Start(Request request) {
    auto ticket=std::make_shared<Ticket>();
    ticket->request=std::move(request);
    auto& st=State();
    std::lock_guard guard(st.mutex);
    if (st.pending) st.pending->result=std::make_shared<Result>();
    st.pending=ticket;
    if (!st.running) {
        st.running=true;
        try { std::thread(Run).detach(); }
        catch (...) { st.running=false; st.pending.reset(); ticket->result=std::make_shared<Result>(); }
    }
    return ticket;
}
inline std::shared_ptr<const Result> Poll(const std::shared_ptr<Ticket>& ticket) {
    if (!ticket) return {};
    std::lock_guard guard(State().mutex);
    return ticket->result;
}
}
