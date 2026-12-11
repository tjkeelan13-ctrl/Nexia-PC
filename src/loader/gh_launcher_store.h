// Controller storefront. Catalog items never enter the library through this screen.
#pragma once
#include "gh_store_catalog_io.h"
#include "gh_store_product_io.h"
#include "gh_ui_page_store.h"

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

static uint32_t LuiSteamCatalogProduct(const GhStoreCard& card) {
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
    ghinput::MenuController input;
    for (;;) {
        const WORD pressed=LuiStorePressed(input);
        if (pressed & ghinput::B) {
            if (!qr) return 0;
            qr=false;
            input.Reset();
        }
        const auto license=ownership.Poll();
        vm.confirmed=license==Ownership::Owned;
        if (!qr) {
            if (pressed & ghinput::DpadUp) vm.selected=(std::max)(0,vm.selected-1);
            if (pressed & ghinput::DpadDown) vm.selected=(std::min)(2,vm.selected+1);
            if (pressed & ghinput::LB) vm.scroll=(std::max)(0,vm.scroll-1);
            if (pressed & ghinput::RB) ++vm.scroll;
            if (pressed & ghinput::A) {
                if (vm.selected==0) { showLicense=false; link.OpenOnXbox(); }
                if (vm.selected==1) { qr=true; input.Reset(); }
                if (vm.selected==2) {
                    if (vm.confirmed) return card.app;
                    showLicense=true;
                    if (license!=Ownership::Checking && license!=Ownership::WaitingForSteam) ownership.Start();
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
            if (showLicense) vm.status=LuiStoreOwnershipMessage(ownership.Poll());
            else if (link.Result()==Status::Opening) vm.status=L"Opening the Steam page on Xbox…";
            else if (link.Result()==Status::Opened) vm.status=L"Steam opened in the browser. After checkout, choose Check ownership.";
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

static uint32_t LuiOpenSteamStore(bool resume = false) {
    static LuiStorePlace place;
    if (!resume) place={};
    auto& cursor=place.focus;
    constexpr ghcatalog::Feed feeds[]={ghcatalog::Feed::Search,ghcatalog::Feed::NewReleases,
                                      ghcatalog::Feed::TopSellers,ghcatalog::Feed::Deals};
    auto request=[&](bool force=false) {
        ghcatalog::Request(feeds[cursor.category],cursor.category==0 ? ghrepo::Narrow(place.term) : std::string{},force);
    };
    request();
    struct ClearArt { ~ClearArt() { ghart::SetCatalog({}); } } cleanup;
    std::shared_ptr<const ghcatalog::Page> page;
    ghinput::MenuController input;
    GhStoreBrowseVM vm;
    for (;;) {
        const WORD key=LuiStorePressed(input);
        if (key & ghinput::B) {
            if (cursor.rail) return 0;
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
        if (category!=cursor.category) { place.product=0; page.reset(); vm.cards.clear(); request(); }
        else if (key & ghinput::Y) request(true);
        auto latest=ghcatalog::Snapshot();
        if (latest!=page) {
            const auto keep=cursor.selected<int(vm.cards.size()) ? vm.cards[cursor.selected].app : 0;
            page=std::move(latest);
            vm.cards.clear();
            std::vector<std::pair<uint32_t,std::string>> art;
            if (page && page->feed==feeds[cursor.category]) {
                for (const auto& item:page->items) {
                    if (item.app==(place.product ? place.product : keep)) cursor.selected=int(vm.cards.size());
                    vm.cards.push_back({item.app,GhUtf8ToW(item.name),GhUtf8ToW(item.price),item.discount});
                    art.emplace_back(item.app,item.image);
                }
                const bool any=!vm.cards.empty();
                if (cursor.category==0 && place.term.empty()) vm.status=L"Select Search to enter a game title.";
                else if (page->failed) vm.status=any ? L"Showing saved results. Y refreshes the Store." : L"Steam Store is unavailable. Press Y to retry.";
                else if (page->loading) vm.status=any ? L"Updating…" : L"Loading games…";
                else vm.status=any ? L"" : cursor.category==0 ? L"No games found. Select Search to try another title." : L"No games listed in this category.";
                if (!page->loading || any) cursor.Clamp(int(vm.cards.size()));
            } else vm.status=L"Loading games…";
            ghart::SetCatalog(art);
        }
        bool open=place.product && !vm.cards.empty() && vm.cards[cursor.selected].app==place.product;
        if (place.product && page && !page->loading && !open) place.product=0;
        if (key & ghinput::A) {
            if (!cursor.rail) open=!vm.cards.empty();
            else if (cursor.category==0) {
                if (LuiSteamStoreSearch(place.term)) {
                    cursor.Category(0);
                    cursor.rail=place.term.empty();
                    vm.cards.clear(); page.reset(); request(true);
                }
                input.Reset();
            } else if (!vm.cards.empty()) cursor.rail=false;
            else request(true);
        }
        if (open) {
            auto app=LuiSteamCatalogProduct(vm.cards[cursor.selected]);
            place.product=app;
            cursor.rail=false;
            if (app) return app;
            input.Reset();
        }
        vm.category=cursor.category; vm.selected=cursor.selected; vm.rail=cursor.rail; vm.query=place.term;
        ghart::BeginFrame();
        g_lui.dc->BeginDraw(); GhUiPageStore(vm); g_lui.dc->EndDraw();
        LuiPresent(); Sleep(16);
    }
}
