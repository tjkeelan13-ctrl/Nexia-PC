#include "gh_store_link.h"
#include "gh_steam_library_source.h"
#include <cassert>
#include <iostream>

// Exercise the store's actual adapter against the same provider ABI as the launcher.
struct Addon { bool signedIn{}; GhAddonApi api{}; const GhAddonApi* library{}; } g_luiAddons[1];
static int g_luiAddonN = 1;
static std::atomic<unsigned> g_luiSteamAccountGeneration{1};
static std::shared_ptr<ghsteamlib::LibraryRefresh> g_luiLibraryRefresh;
static bool needsQr = false;
static bool LuiSteamQrRequired() { return needsQr; }
static int calls = 0, enumerations = 0;
static std::vector<GhAddonRow> rows;

static void LuiPollLibraryRefresh() {
    if (!g_luiLibraryRefresh || !g_luiLibraryRefresh->done.load()) return;
    if (g_luiLibraryRefresh->result == -2 || g_luiLibraryRefresh->result == -3) {
        ++g_luiSteamAccountGeneration;
        g_luiAddons[0].signedIn = false;
    }
    g_luiLibraryRefresh.reset();
}
static void LuiRefreshLibrary(int slot) {
    if (g_luiLibraryRefresh) { g_luiLibraryRefresh->RetryNow(); return; }
    ++calls;
    g_luiLibraryRefresh = std::make_shared<ghsteamlib::LibraryRefresh>();
    g_luiLibraryRefresh->slot = slot;
    g_luiLibraryRefresh->generation = g_luiSteamAccountGeneration.load();
}
#include "gh_store_ownership.h"

static void Complete(int result = 0) {
    g_luiLibraryRefresh->result = result;
    g_luiLibraryRefresh->done.store(true);
}

int main() {
    using ghstorelink::Ownership;
    using ghstorelink::Status;
    assert(ghstorelink::ProductUrl(0).empty());
    assert(ghstorelink::ProductUrl(UINT32_MAX) == "https://store.steampowered.com/app/4294967295/");

    ghstorelink::BrowserRequest browser;
    ghstorelink::BrowserRequest::ResultState completion;
    unsigned starts = 0;
    auto start = [&](const std::string& url, auto state) {
        assert(url == "https://store.steampowered.com/app/70/");
        completion = state;
        ++starts;
    };
    assert(browser.Result() == Status::Idle);
    browser.Open(0, start);
    assert(!starts && browser.Result() == Status::Unavailable);
    browser.Open(70, start); browser.Open(70, start);
    assert(starts == 1 && browser.Result() == Status::Opening);
    completion->store(Status::Unavailable);
    browser.Open(70, start);
    assert(starts == 2);
    completion->store(Status::Opened);
    assert(browser.Result() == Status::Opened);

    auto& addon = g_luiAddons[0];
    auto& api = addon.api;
    api.size = sizeof(api); api.abi = GH_ADDON_ABI; api.id = "steam";
    api.signIn = [](wchar_t*, uint32_t) { return 0; };
    api.acquire = [](const GhAddonRow*, int) { return 0; };
    api.enumerate = [](void* ctx, void(*emit)(void*,const GhAddonRow*)) {
        ++enumerations;
        for (const auto& row : rows) emit(ctx,&row);
    };
    api.beginLibrarySession = [](wchar_t*, uint32_t,int) { return 0; };
    api.refreshLibrary = [] { return 0; };
    addon.library = &api;
    LuiStoreOwnershipCheck purchase(70);
    assert(purchase.Poll() == Ownership::Idle && purchase.Start() == Ownership::SignInRequired);
    assert(!calls && !enumerations);
    addon.signedIn = true;
    LuiRefreshLibrary(0); // An unrelated request may already have the pre-checkout list.
    assert(purchase.Start() == Ownership::Checking && calls == 1);
    g_luiLibraryRefresh->waiting = true;
    assert(purchase.Poll() == Ownership::WaitingForSteam && enumerations == 0);
    GhAddonRow offer{}; offer.size = sizeof(offer); offer.app = 70; offer.kind = GH_ROW_LAUNCH;
    GhAddonRow other = offer; other.kind = GH_ROW_ACQUIRE; other.app = 71;
    GhAddonRow shortRow = offer; shortRow.kind = GH_ROW_ACQUIRE; shortRow.size = sizeof(uint32_t);
    rows = {offer, other, shortRow};
    Complete();
    assert(purchase.Poll() == Ownership::Checking && calls == 2 && enumerations == 1);
    Complete();
    assert(purchase.Poll() == Ownership::NotFound && calls == 2 && enumerations == 2);
    assert(purchase.Start() == Ownership::Checking);
    offer.kind = GH_ROW_ACQUIRE; rows.push_back(offer); Complete();
    assert(purchase.Poll() == Ownership::Owned);
    assert(purchase.Poll() == Ownership::Owned && enumerations == 3);
    ++g_luiSteamAccountGeneration;
    assert(purchase.Poll() == Ownership::AccountChanged);

    assert(purchase.Start() == Ownership::Checking); Complete(-3);
    assert(purchase.Poll() == Ownership::AccountChanged && enumerations == 3);
    assert(purchase.Start() == Ownership::SignInRequired);
    addon.signedIn = true; needsQr = true;
    assert(purchase.Start() == Ownership::SignInRequired);
    needsQr = false;
    assert(purchase.Start() == Ownership::Checking); Complete(1);
    assert(purchase.Poll() == Ownership::Unavailable && enumerations == 3);
    assert(purchase.Start() == Ownership::Checking);
    needsQr = true; assert(purchase.Poll() == Ownership::SignInRequired);
    std::cout << "Official product handoff, retry and authenticated purchase ownership passed\n";
}
