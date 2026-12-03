// UI-thread state for the lifetime of one open game page.
#pragma once
#include "gh_store_movie.h"
#include "gh_ui_store.h"

static winrt::fire_and_forget LuiOpenStorePage(uint32_t app, std::shared_ptr<std::atomic<int>> result)
{
    try {
        auto uri = winrt::Windows::Foundation::Uri(L"https://store.steampowered.com/app/" + std::to_wstring(app) + L"/");
        bool opened = co_await winrt::Windows::System::Launcher::LaunchUriAsync(uri);
        result->store(opened ? 1 : -1);
    } catch (...) { result->store(-1); }
}

struct LuiTitleView {
    ghtitle::Scroll scroll;
    uint32_t app = 0;
    bool owned = false;
    std::shared_ptr<const ghstore::Page> page;
    GhTitleListing listing;
    std::unique_ptr<ghstore::Movie> movie;
    std::shared_ptr<std::atomic<int>> browser;

    void Refresh(const LauncherItem& it) {
        const bool store = strcmp(it.source, "custom") && ghstore::Owned(it.app);
        if (app != it.app || owned != store) {
            *this = {};
            app = it.app;
            owned = store;
            if (owned) {
                listing.description = L"Loading Steam store details…";
                ghstore::Request(app);
            }
        }
        if (!owned || movie) return;
        auto fresh = ghstore::Snapshot(app);
        if (!fresh || fresh == page) return;
        page = std::move(fresh);
        listing = {};
        if (!page->available) {
            listing.description = L"Steam store details are unavailable.";
            return;
        }
        const auto& data = page->details;
        listing.description = GhUtf8ToW(data.description);
        if (!data.developer.empty()) listing.credits = L"Developer  ·  " + GhUtf8ToW(data.developer);
        if (!data.publisher.empty()) {
            if (!listing.credits.empty()) listing.credits += L"\n";
            listing.credits += L"Publisher  ·  " + GhUtf8ToW(data.publisher);
        }
        if (data.positive >= 0) {
            listing.rating = GhUtf8ToW(data.reviewLabel);
            if (!listing.rating.empty()) listing.rating += L"  ·  ";
            listing.rating += std::to_wstring(data.positive) + L"% positive";
            listing.ratingCount = std::to_wstring(data.reviewCount) + L" player reviews";
        }
        for (const auto& trailer : data.trailers) listing.trailers.push_back(GhUtf8ToW(trailer.name));
    }

    bool Back() {
        if (!movie) return false;
        movie.reset();
        browser.reset();
        return true;
    }
    void Move(int direction) {
        const int previous = scroll.index;
        scroll.Move(direction);
        if (scroll.index != previous) Back();
    }
    bool Activate() {
        if (scroll.index == 0) return false; // Normal Play / Install / Resume handler.
        const int i = scroll.Current().trailer;
        if (!page || i < 0 || i >= static_cast<int>(page->details.trailers.size())) return true;
        if (movie && movie->Failed()) {
            if (browser->exchange(2) != 2) LuiOpenStorePage(app, browser);
        } else if (!movie || movie->Ended()) {
            browser = std::make_shared<std::atomic<int>>(0);
            movie = std::make_unique<ghstore::Movie>(page->details.trailers[i].url);
        } else movie->Toggle();
        return true;
    }
    void Draw(const LauncherItem& it, GhUiModalVM& vm) {
        Refresh(it);
        GhTitleVideo video;
        if (movie) {
            movie->Update();
            video.trailer = scroll.Current().trailer;
            if (movie->Failed()) {
                video.action = L"Open Steam store";
                video.status = browser->load() < 0 ? L"Browser unavailable" : L"Playback unavailable";
            } else {
                video.status = L"Opening trailer…";
                video.action = movie->Ended() ? L"Replay" : movie->paused ? L"Resume" : L"Pause";
                if (movie->HasFrame()) {
                    video.context = movie.get();
                    video.draw = [](void* m, const D2D1_RECT_F& box) { static_cast<ghstore::Movie*>(m)->Draw(box); };
                }
            }
        }
        GhUiGamePage(vm, listing, scroll, video, true);
    }
};
