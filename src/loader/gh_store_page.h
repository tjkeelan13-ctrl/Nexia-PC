// Title details run on the picker thread and never enter the guest's input path.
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

static void LuiBrowseStore(const LauncherItem& it)
{
    if (!ghstore::Owned(it.app) || !strcmp(it.source, "custom")) return;
    ghstore::Request(it.app);
    int section = 0;
    float scroll = 0.f;
    WORD prev = 0xffff;
    bool stickReady = false;
    std::unique_ptr<ghstore::Movie> movie;
    std::shared_ptr<const ghstore::Page> playingPage;
    auto browser = std::make_shared<std::atomic<int>>(0);
    while (true) {
        WORD key = LuiPadPressed(prev);
        {
            std::lock_guard lock(g_padMutex);
            auto x = g_padState.sThumbLX, y = g_padState.sThumbLY;
            if (abs(int(x)) < 9000 && abs(int(y)) < 9000) stickReady = true;
            else if (stickReady && (abs(int(x)) > 18000 || abs(int(y)) > 18000)) {
                key |= abs(int(x)) > abs(int(y)) ? (x > 0 ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT) :
                                                  (y > 0 ? XINPUT_GAMEPAD_DPAD_UP : XINPUT_GAMEPAD_DPAD_DOWN);
                stickReady = false;
            }
        }
        if (key & XINPUT_GAMEPAD_B) {
            if (!movie) return;
            movie.reset();
            playingPage.reset();
        }
        const auto page = movie ? playingPage : ghstore::Snapshot(it.app);
        const auto* data = page && page->available ? &page->details : nullptr;
        const int count = data ? static_cast<int>(data->trailers.size()) + 2 : 1;
        if (!movie) {
            int next = section;
            if (key & XINPUT_GAMEPAD_DPAD_LEFT) --next;
            if (key & XINPUT_GAMEPAD_DPAD_RIGHT) ++next;
            next = std::clamp(next, 0, count - 1);
            if (section != next) { section = next; scroll = 0; browser = std::make_shared<std::atomic<int>>(0); }
            if (key & XINPUT_GAMEPAD_DPAD_DOWN) scroll += 2 * GhUiLineHeight(GH_TYPE_ITEM);
            if (key & XINPUT_GAMEPAD_DPAD_UP) scroll -= 2 * GhUiLineHeight(GH_TYPE_ITEM);
            if ((key & XINPUT_GAMEPAD_A) && section >= 2) {
                playingPage = page;
                movie = std::make_unique<ghstore::Movie>(data->trailers[section - 2].url);
            }
        } else if (key & XINPUT_GAMEPAD_A) {
            if (movie->Failed()) {
                if (browser->exchange(2) != 2) LuiOpenStorePage(it.app, browser);
            } else if (movie->Ended()) movie = std::make_unique<ghstore::Movie>(data->trailers[section - 2].url);
            else movie->Toggle();
        }
        if (movie) movie->Update();
        const wchar_t* label = section == 0 ? L"About" : section == 1 ? L"Player reviews" : L"Trailer";
        GhUiChrome chrome;
        chrome.title.setElided(it.display.c_str());
        std::wstring status = L"Steam  /  "; status += label;
        if (page && page->saved) status += L"  ·  saved details";
        chrome.status.setElided(status.c_str());
        chrome.counter.set((std::to_wstring(section + 1) + L" / " + std::to_wstring(count)).c_str());
        if (movie) chrome.addHint(GH_GLYPH_A, movie->Failed() ? L"Open Steam store" : movie->Ended() ? L"Replay" :
                                  movie->paused ? L"Resume" : L"Pause");
        else {
            if (count > 1) chrome.addHint(GH_GLYPH_LEFTRIGHT, L"Section");
            if (section == 0 && data && !data->description.empty()) chrome.addHint(GH_GLYPH_UPDOWN, L"Scroll");
            if (section >= 2) chrome.addHint(GH_GLYPH_A, L"Watch trailer");
        }
        chrome.addHint(GH_GLYPH_B, L"Back");
        g_lui.dc->BeginDraw();
        ghart::BeginFrame();
        auto body = GhUiPageChrome(chrome);
        if (movie && movie->HasFrame() && !movie->Failed()) {
            GhUiFill(body, GH_ROLE_BLACK, 0);
            movie->Draw(body);
        } else {
            std::wstring heading = label, copy;
            if (!page) copy = L"Loading Steam store details…";
            else if (!data) copy = L"Steam store details are unavailable. Your library and play controls are available offline.";
            else if (section == 0) {
                copy = GhUtf8ToW(data->description);
                if (copy.empty()) copy = L"Steam has no description for this title.";
                if (!data->developer.empty()) copy += L"\n\nDeveloper  ·  " + GhUtf8ToW(data->developer);
                if (!data->publisher.empty()) copy += L"\nPublisher  ·  " + GhUtf8ToW(data->publisher);
            } else if (section == 1) {
                if (data->positive >= 0) {
                    heading = data->reviewLabel.empty() ? L"Steam user reviews" : GhUtf8ToW(data->reviewLabel);
                    copy = std::to_wstring(data->positive) + L"% positive across " + std::to_wstring(data->reviewCount) +
                           L" Steam user reviews.\n\nSource  ·  Steam store review summary";
                } else copy = L"Steam has no aggregate review score for this title.";
            } else {
                heading = GhUtf8ToW(data->trailers[section-2].name);
                if (!movie) copy = L"Watch the official trailer from the Steam store.";
                else if (movie->Failed()) copy = browser->load() < 0 ? L"No browser was available to open Steam." :
                    L"The media player could not play this trailer. Open the Steam store to watch in the browser.";
                else copy = L"Opening trailer…";
            }
            GhUiStoreText(body, it.app, heading.c_str(), copy.c_str(), scroll);
        }
        g_lui.dc->EndDraw();
        LuiPresent();
        Sleep(16);
    }
}
