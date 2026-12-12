// Controller storefront. Catalog items never enter the library through this screen.
#pragma once
#include "gh_store_catalog_io.h"
#include "gh_store_product_io.h"
#include "gh_ui_page_store.h"
#include "gh_store_discover_io.h"

// Browsing is anonymous. Keep the launcher's existing signed-in session check
// ticking while a Store page owns the UI loop, including after browser return.
static WORD LuiStorePressed(ghinput::MenuController& input) {
    static ULONGLONG nextCheck = 0;
    const auto pressed = LuiMenuPressed(input);
    const auto now = GetTickCount64();
    if (now >= nextCheck) {
        LuiCheckSteamAccount();
        nextCheck = now + 1000;
    }
    return pressed;
}

static const wchar_t* LuiStoreOwnershipMessage(ghstorelink::Ownership result) {
    using enum ghstorelink::Ownership;
    switch (result) {
    case Checking: return L"Checking your Steam library…";
    case WaitingForSteam: return L"Waiting for Steam… You can keep browsing.";
    case Owned: return L"Steam confirmed this game in your library.";
    case NotFound: return L"Steam hasn’t listed this game in your library yet. You can check again after checkout.";
    case SignInRequired: return L"Sign in to Nexia through System → Updates → Steam to check your library.";
    case AccountChanged: return L"The active Steam account changed. Check its library again.";
    case Unavailable: return L"Steam couldn’t confirm ownership. Check your connection and try again.";
    default: return L"";
    }
}

// Retain only navigation when opening an authenticated library title. The next
// visit verifies ownership afresh, including when the same account signs in again.
struct LuiStorePlace {
    ghstorebrowse::Focus focus;
    std::wstring term;
    uint32_t product=0;
};

static std::wstring LuiWishlistOwner() {
    if (LuiSteamQrRequired()) return {};
    for (int i=0;i<g_luiAddonN;++i) {
        const auto& addon=g_luiAddons[i];
        if (!addon.signedIn || !ghsteamlib::IsLibraryProvider(addon.api) || !GH_ADDON_HAS(&addon.api,account)) continue;
        wchar_t buf[128]{};
        const auto n=addon.api.account(buf,128);
        if (n && n<128) return std::wstring(buf,n);
    }
    return {};
}
static const wchar_t* LuiStoreBadge(uint32_t app) {
    const auto v=ghcompat::Find(app);
    if (!v.have || !v.exact) return L"Untested here";
    switch (v.status) {
    case ghcompat::StPerfect: return L"Plays through";
    case ghcompat::StPlayable: return L"Playable";
    case ghcompat::StMenu: return L"Menus only";
    case ghcompat::StBoot: return L"Starts only";
    case ghcompat::StWontRun: return L"Does not run";
    default: return L"Untested here";
    }
}
static uint32_t LuiSteamCatalogProduct(const GhStoreCard& card,ghwish::Shelf& shelf,
                                        const ghcatalog::Item& listing,bool fresh) {
    using ghstorelink::Ownership;
    using ghstorelink::Status;
    LuiSteamStoreLink link(card.app);
    LuiStoreOwnershipCheck ownership(card.app);
    GhStoreProductVM vm;
    vm.card=card;
    vm.compatibility=ghcompat::LineFor(card.app);
    if (vm.compatibility.empty()) vm.compatibility=L"Xbox compatibility unknown";
    vm.description=L"See the Steam page for more details.";
    ghproduct::Request(card.app);
    struct ClearSelection { ~ClearSelection() { ghproduct::Clear(); } } cleanup;
    std::shared_ptr<const ghproduct::Page> detail;
    bool qr=false, showLicense=false;
    std::wstring wishMessage;
    const unsigned account=g_luiSteamAccountGeneration.load();
    auto returning=std::make_shared<ghdiscover::CheckoutReturn>();
    winrt::Windows::UI::Core::CoreWindow::Activated_revoker activation;
    winrt::Windows::UI::Core::CoreWindow::VisibilityChanged_revoker visibility;
    try {
        const auto window=winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread();
        activation=window.Activated(winrt::auto_revoke,[returning](auto const&,auto const& args) {
            returning->Activity(args.WindowActivationState()!=winrt::Windows::UI::Core::CoreWindowActivationState::Deactivated);
        });
        visibility=window.VisibilityChanged(winrt::auto_revoke,[returning](auto const&,auto const& args) {
            returning->Activity(args.Visible());
        });
    } catch (...) { /* The explicit ownership check also works without focus events. */ }
    vm.wishlisted=shelf.Has(card.app);
    ghinput::MenuController input;
    for (;;) {
        const WORD pressed=LuiStorePressed(input);
        if (g_luiSteamAccountGeneration.load()!=account) return 0;
        if (returning->Take(link.Result()==Status::Opened)) {
            wishMessage.clear(); showLicense=true; ownership.Start();
        }
        if (pressed & ghinput::B) {
            if (!qr) return 0;
            qr=false;
            input.Reset();
        }
        const auto license=ownership.Poll();
        vm.confirmed=license==Ownership::Owned;
        if (!qr) {
            if (pressed & ghinput::DpadUp) vm.selected=(std::max)(0,vm.selected-1);
            if (pressed & ghinput::DpadDown) vm.selected=(std::min)(3,vm.selected+1);
            if (pressed & ghinput::LB) vm.scroll=(std::max)(0,vm.scroll-1);
            if (pressed & ghinput::RB) ++vm.scroll;
            if (pressed & ghinput::A) {
                wishMessage.clear();
                if (vm.selected==0) {
                    if (link.Result()!=Status::Opening) returning->Start();
                    showLicense=false; link.OpenOnXbox();
                }
                if (vm.selected==1) { qr=true; input.Reset(); }
                if (vm.selected==2) {
                    returning->armed=false;
                    if (vm.confirmed) return card.app;
                    showLicense=true;
                    if (license!=Ownership::Checking && license!=Ownership::WaitingForSteam) ownership.Start();
                }
                if (vm.selected==3) {
                    const auto result=shelf.Toggle(listing,ghcatalog::Country(),fresh);
                    vm.wishlisted=shelf.Has(card.app);
                    using enum ghwish::Result;
                    if (result==Added) wishMessage=L"Saved to your local wishlist.";
                    else if (result==Removed) wishMessage=L"Removed from your local wishlist.";
                    else if (result==Full) wishMessage=L"Your wishlist is full. Remove a game to save another.";
                    else if (result==NoAccount) wishMessage=L"Sign in to Steam in Nexia to use your local wishlist.";
                    else wishMessage=L"Couldn’t save this change to the console.";
                }
            }
        }
        if (qr) {
            link.DrawQr();
        } else {
            auto fresh=ghproduct::Snapshot(card.app);
            if (fresh!=detail) {
                detail=std::move(fresh);
                vm.meta.clear();
                const auto* data=detail ? &detail->details : nullptr;
                vm.description=data && !data->description.empty() ? GhUtf8ToW(data->description) :
                    detail && detail->loading ? L"Loading game details…" : L"See the Steam page for more details.";
                if (data) {
                    vm.meta=GhUtf8ToW(data->developer.empty() ? data->publisher : data->developer);
                    if (!data->reviewLabel.empty()) {
                        if (!vm.meta.empty()) vm.meta+=L"   ·   ";
                        vm.meta+=GhUtf8ToW(data->reviewLabel);
                    }
                }
            }
            vm.status.clear();
            if (!wishMessage.empty()) vm.status=wishMessage;
            else if (showLicense) vm.status=LuiStoreOwnershipMessage(ownership.Poll());
            else if (link.Result()==Status::Opening) vm.status=L"Opening the Steam page on Xbox…";
            else if (link.Result()==Status::Opened) vm.status=L"Steam opened in the browser. Return to Nexia after checkout to check your library.";
            else if (link.Result()==Status::Unavailable) vm.status=L"The Xbox browser couldn’t open Steam. Choose Show Steam QR code to continue on another device.";
            ghart::BeginFrame();
            g_lui.dc->BeginDraw();
            const int lastStep=GhUiPageStoreProduct(vm);
            vm.scroll=(std::min)(vm.scroll,lastStep);
            g_lui.dc->EndDraw();
        }
        LuiPresent(); Sleep(16);
    }
}

// A local keyboard always works with the controller. The optional system
// keyboard also accepts text in the player's preferred language.
static bool LuiSteamStoreSearch(std::wstring& term) {
    std::wstring edit=term;
    int row=1, column=0;
    bool system=false, accepted=false;
    const std::wstring libraryTerm=g_pickQuery;
    const int libraryStart=g_pickSelStart, libraryEnd=g_pickSelEnd;
    const bool libraryChanged=g_pickQueryChanged;
    ghinput::MenuController input;
    for (;;) {
        const WORD key=LuiStorePressed(input);
        if (system) {
            if ((key & XINPUT_GAMEPAD_START) || !g_pickOskOpen || (key & ghinput::B)) {
                edit=g_pickQuery.substr(0,64);
                PickerOskHide();
                system=false; row=4; column=2; input.Reset();
                if (key & XINPUT_GAMEPAD_START) { accepted=true; break; }
            }
        } else {
            if (key & ghinput::B) break;
            if (key & XINPUT_GAMEPAD_START) { accepted=true; break; }
            if (key & ghinput::DpadUp) row=(std::max)(0,row-1);
            if (key & ghinput::DpadDown) row=(std::min)(4,row+1);
            if (key & ghinput::DpadLeft) --column;
            if (key & ghinput::DpadRight) ++column;
            column=std::clamp(column,0,GhStoreKeyCount(row)-1);
            if (key & ghinput::A) {
                if (row==4 && column==2) { accepted=true; break; }
                if (row==4 && column==1) {
                    if (!edit.empty()) {
                        const auto last=edit.back(); edit.pop_back();
                        if (last>=0xDC00 && last<=0xDFFF && !edit.empty() && edit.back()>=0xD800 && edit.back()<=0xDBFF)
                            edit.pop_back();
                    }
                } else if (edit.size()<64) edit+=row==4 ? L' ' : GhStoreKeys[row][column];
            }
            if (key & ghinput::X) {
                g_pickQuery=edit;
                PickerOskShow();
                system=g_pickOskOpen;
                input.Reset();
            }
        }
        g_lui.dc->BeginDraw(); GhUiPageStoreSearch(system ? g_pickQuery : edit,row,column,system); g_lui.dc->EndDraw();
        LuiPresent(); Sleep(16);
    }
    if (system) PickerOskHide();
    g_pickQuery=libraryTerm; g_pickSelStart=libraryStart; g_pickSelEnd=libraryEnd; g_pickQueryChanged=libraryChanged;
    {
        std::lock_guard lock(g_pickKbMu);
        g_pickKbChars.clear(); g_pickKbBack=0; g_pickKbClear=false;
    }
    if (accepted) term=GhUtf8ToW(ghcatalog::SearchTerm(ghrepo::Narrow(edit)));
    return accepted;
}

struct LuiStoreRoute {
    uint32_t app=0;
    bool library=false;
    std::wstring guest;
    std::string source;
    explicit operator bool() const { return app || library; }
};
static LuiStoreRoute LuiOpenSteamStore(const std::vector<LauncherItem>& library,bool resume=false,bool search=false) {
    static LuiStorePlace place;
    const unsigned generation=g_luiSteamAccountGeneration.load();
    if (!resume) {
        place={};
        if (search) {
            place.focus.Category(0);
            if (!LuiSteamStoreSearch(place.term)) return {};
            place.focus.rail=place.term.empty();
        }
    }
    auto& cursor=place.focus;
    if (generation!=g_luiSteamAccountGeneration.load()) { place={}; return {}; }
    const auto owner=LuiWishlistOwner();
    ghwish::Shelf shelf;
    const bool wishlistReady=shelf.SelectAccount(owner);
    constexpr int Wishlist=4, Recommended=5;
    constexpr ghcatalog::Feed feeds[]={ghcatalog::Feed::Search,ghcatalog::Feed::NewReleases,
                                      ghcatalog::Feed::TopSellers,ghcatalog::Feed::Deals};
    std::vector<const LauncherItem*> seeds;
    if (!owner.empty()) for (const auto& it:library) {
        if (it.app && g_luiOwnedApps.count(it.app) && std::strcmp(it.source,"custom") && it.kind!=LauncherItem::kPlaceholder)
            seeds.push_back(&it);
    }
    std::sort(seeds.begin(),seeds.end(),[](auto* a,auto* b) {
        if (a->lastPlayed!=b->lastPlayed) return a->lastPlayed>b->lastPlayed;
        if (a->playForever!=b->playForever) return a->playForever>b->playForever;
        return a->app<b->app;
    });
    std::vector<uint32_t> seedIds;
    std::wstring seedNames;
    for (auto* seed:seeds) {
        if (std::find(seedIds.begin(),seedIds.end(),seed->app)!=seedIds.end()) continue;
        seedIds.push_back(seed->app);
        if (!seedNames.empty()) seedNames+=L" and ";
        seedNames+=seed->display;
        if (seedIds.size()==2) break;
    }

    std::shared_ptr<ghdiscover::Ticket> recJob,priceJob;
    std::shared_ptr<const ghdiscover::Result> recs,prices;
    std::shared_ptr<const ghcatalog::Page> page;
    const auto country=ghcatalog::Country();
    bool dirty=true,pricesSaved=true;
    int artworkPage=-1;
    std::string query;
    auto request=[&](bool force=false) {
        dirty=true;
        if (cursor.category<Wishlist) {
            query=cursor.category==0 ? ghrepo::Narrow(place.term) : std::string{};
            ghcatalog::Request(feeds[cursor.category],query,force);
        } else if (cursor.category==Recommended && !seedIds.empty() && (!recJob || (force && recs))) {
            ghdiscover::Request batch;
            batch.seeds=seedIds;batch.owned=g_luiOwnedApps;
            recs.reset();recJob=ghdiscover::Start(std::move(batch));
        } else if (cursor.category==Wishlist && !shelf.Rows().empty() && (!priceJob || (force && prices))) {
            ghdiscover::Request batch; batch.prices=true;
            for (const auto& entry:shelf.Rows()) batch.wishlist.push_back(entry.item);
            prices.reset();priceJob=ghdiscover::Start(std::move(batch));
        }
    };
    request();
    struct ClearArt { ~ClearArt() { ghart::SetCatalog({}); ghcatalog::SetVisibleExtras({}); } } cleanup;
    ghinput::MenuController input;
    GhStoreBrowseVM vm;
    for (;;) {
        const WORD key=LuiStorePressed(input);
        if (generation!=g_luiSteamAccountGeneration.load()) { place={}; return {}; }
        if (key & ghinput::B) {
            if (cursor.rail) return {};
            cursor.rail=true;
        }
        const int category=cursor.category;
        if (key & ghinput::LB) cursor.Category((category+ghstorebrowse::Categories-1)%ghstorebrowse::Categories);
        else if (key & ghinput::RB) cursor.Category((category+1)%ghstorebrowse::Categories);
        else {
            using enum ghstorebrowse::Direction;
            if (key & ghinput::DpadUp) cursor.Move(Up,int(vm.cards.size()));
            if (key & ghinput::DpadDown) cursor.Move(Down,int(vm.cards.size()));
            if (key & ghinput::DpadLeft) cursor.Move(Left,int(vm.cards.size()));
            if (key & ghinput::DpadRight) cursor.Move(Right,int(vm.cards.size()));
        }
        if (category!=cursor.category) { place.product=0; vm.cards.clear(); request(); }
        else if (key & ghinput::Y) request(true);
        const auto latest=ghcatalog::Snapshot();
        if (latest!=page) { page=latest;dirty=true; }
        auto completed=recs ? recs : ghdiscover::Poll(recJob);
        if (completed!=recs) { recs=std::move(completed);dirty=true; }
        completed=prices ? prices : ghdiscover::Poll(priceJob);
        if (completed!=prices) {
            prices=std::move(completed);
            if (prices) pricesSaved=shelf.Observe(prices->items,country)!=ghwish::Result::Unavailable;
            dirty=true;
        }
        const bool catalog=cursor.category<Wishlist && page && page->feed==feeds[cursor.category] &&
            (cursor.category!=0 || page->query==query);
        const bool fresh=catalog && !page->loading && !page->cached && !page->failed;
        if (dirty) {
            const auto keep=cursor.selected<int(vm.cards.size()) ? vm.cards[cursor.selected].app : 0;
            vm.cards.clear(); vm.status.clear();
            std::vector<uint32_t> extras;
            std::unordered_set<uint32_t> localApps;
            if (cursor.category==0 && !place.term.empty()) {
                const auto matches=ghdiscover::LibrarySearch(library,g_luiOwnedApps,[&](const std::wstring& name) {
                    return LuiContainsI(name,place.term);
                });
                for (auto i:matches) {
                    const auto& it=library[i];
                    if (it.app) localApps.insert(it.app);
                    GhStoreCard c{it.app,it.display,it.kind==LauncherItem::kAcquire ? L"Owned · Ready to install" :
                        it.incomplete ? L"Library · Partial install" : L"Installed"};
                    c.compatibility=LuiStoreBadge(it.app); c.libraryRow=int(i);
                    vm.cards.push_back(std::move(c));
                }
            }
            auto product=[&](const ghcatalog::Item& item,std::wstring price={}) {
                if (localApps.count(item.app)) return;
                GhStoreCard c{item.app,GhUtf8ToW(item.name),price.empty() ? GhUtf8ToW(item.price) : std::move(price),item.discount};
                c.compatibility=LuiStoreBadge(item.app);c.image=item.image;c.quote=item.price;
                if (cursor.category==0) c.price=c.price.empty() ? L"Steam Store" : L"Steam Store · "+c.price;
                vm.cards.push_back(std::move(c));
                if (cursor.category>=Wishlist) extras.push_back(item.app);
            };
            bool loading=false;
            if (catalog) {
                for (const auto& item:page->items) product(item);
                loading=page->loading;
                if (!cursor.category && place.term.empty()) vm.status=L"Select Search to find installed, owned and Store games.";
                else if (page->failed) vm.status=vm.cards.empty() ? L"Steam Store is unavailable. Press Y to retry." :
                    cursor.category==0 ? L"Steam is unavailable. Showing local matches and saved results." : L"Showing saved results. Y refreshes the Store.";
                else if (loading) vm.status=vm.cards.empty() ? L"Loading games…" : L"Checking the Steam Store…";
                else if (vm.cards.empty()) vm.status=cursor.category==0 ? L"No games found. Select Search to try another title." : L"No games listed in this category.";
            } else if (cursor.category==Wishlist) {
                for (const auto& entry:shelf.Rows()) product(entry.item,entry.Dropped() ? L"Price drop · "+GhUtf8ToW(entry.item.price) : L"");
                if (owner.empty()) vm.status=L"Sign in to Steam in Nexia to use your local wishlist.";
                else if (!wishlistReady) vm.status=L"Couldn’t read the wishlist on this console.";
                else if (vm.cards.empty()) vm.status=L"Open a game in the Store and select Add to wishlist.";
                else if (!pricesSaved) vm.status=L"Couldn’t save the latest prices on the console.";
                else if (prices && !prices->good) vm.status=L"Some Steam prices couldn’t be updated. Y retries.";
                else if (!prices) vm.status=L"Checking current Steam prices…";
                else vm.status=L"Last observed regional prices. Y checks for changes.";
            } else if (cursor.category==Recommended) {
                loading=!recs && !seedIds.empty();
                if (recs) for (const auto& item:recs->items) if (!g_luiOwnedApps.count(item.app)) product(item);
                if (seedIds.empty()) vm.status=L"An owned Steam game is needed for recommendations.";
                else if (loading) vm.status=L"Finding games like "+seedNames+L"…";
                else if (!recs->good) vm.status=L"Steam recommendations are unavailable. Y retries.";
                else if (vm.cards.empty()) vm.status=L"No new suggestions for "+seedNames+L".";
                else vm.status=L"Because you own "+seedNames;
            } else { loading=true;vm.status=L"Loading games…"; }
            ghcatalog::SetVisibleExtras(std::move(extras));artworkPage=-1;
            for (size_t i=0;i<vm.cards.size();++i) if ((place.product || keep) && vm.cards[i].app==(place.product ? place.product : keep)) {
                cursor.selected=int(i);break;
            }
            if (!loading || !vm.cards.empty()) cursor.Clamp(int(vm.cards.size()));
            if (place.product && !loading && (vm.cards.empty() || vm.cards[cursor.selected].app!=place.product)) place.product=0;
            dirty=false;
        }
        // Authorize artwork for this mosaic page even on a long saved wishlist.
        const int first=cursor.selected/ghstorebrowse::Tiles*ghstorebrowse::Tiles;
        if (artworkPage!=first) {
            artworkPage=first;
            std::vector<std::pair<uint32_t,std::string>> art;
            for (int i=first;i<(std::min)(int(vm.cards.size()),first+2*ghstorebrowse::Tiles);++i)
                if (vm.cards[i].libraryRow<0) art.emplace_back(vm.cards[i].app,vm.cards[i].image);
            ghart::SetCatalog(art);
        }
        bool open=place.product && !vm.cards.empty() && vm.cards[cursor.selected].app==place.product;
        if (key & ghinput::A) {
            if (!cursor.rail) open=!vm.cards.empty();
            else if (cursor.category==0) {
                if (LuiSteamStoreSearch(place.term)) {
                    cursor.Category(0);cursor.rail=place.term.empty();vm.cards.clear();request(true);
                }
                input.Reset();
            } else if (!vm.cards.empty()) cursor.rail=false;
            else request(true);
        }
        if (open) {
            const auto& card=vm.cards[cursor.selected];
            if (card.libraryRow>=0) {
                const auto& it=library[card.libraryRow];
                place.product=0;
                return {it.app,true,it.guest,it.source};
            }
            // Preserve the actual observed price in wish records, never the display badge.
            ghcatalog::Item listing{card.app,ghrepo::Narrow(card.name),card.quote,card.image,card.discount};
            if (cursor.category==Wishlist) for (const auto& entry:shelf.Rows()) if (entry.item.app==card.app) { listing=entry.item;break; }
            const auto previousWishCount=shelf.Rows().size();
            auto productCard=card;productCard.price=GhUtf8ToW(listing.price);
            auto app=LuiSteamCatalogProduct(productCard,shelf,listing,fresh);
            if (shelf.Rows().size()!=previousWishCount) {
                priceJob.reset();prices.reset();
                if (cursor.category==Wishlist) request();
            }
            place.product=app;
            cursor.rail=false;
            if (app) return {app};
            dirty=true;input.Reset();
        }
        vm.category=cursor.category;vm.selected=cursor.selected;vm.rail=cursor.rail;vm.query=place.term;
        ghart::BeginFrame();
        g_lui.dc->BeginDraw();GhUiPageStore(vm);g_lui.dc->EndDraw();
        LuiPresent();Sleep(16);
    }
}
