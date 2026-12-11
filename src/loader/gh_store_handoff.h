// Steam checkout runs in the system browser with its own Steam session.
// Included on the launcher UI thread after the common QR drawing functions.
#pragma once
#include "gh_store_link.h"
#include "gh_store_ownership.h"

static winrt::fire_and_forget LuiLaunchSteamProduct(std::string url, ghstorelink::BrowserRequest::ResultState result)
{
    using ghstorelink::Status;
    try {
        auto uri = winrt::Windows::Foundation::Uri(winrt::to_hstring(url));
        bool opened = co_await winrt::Windows::System::Launcher::LaunchUriAsync(uri);
        result->store(opened ? Status::Opened : Status::Unavailable);
    } catch (...) { result->store(Status::Unavailable); }
}

class LuiSteamStoreLink {
public:
    LuiSteamStoreLink() = default;
    explicit LuiSteamStoreLink(uint32_t app) : app_(app) {}
    void OpenOnXbox() { request_.Open(app_, LuiLaunchSteamProduct); }
    ghstorelink::Status Result() const { return request_.Result(); }

    void DrawQr() {
        const auto url = ghstorelink::ProductUrl(app_);
        if (!attempted_ && !url.empty()) {
            attempted_ = true;
            LuiQrMatrix(url, modules_, size_);
        }
        LuiDrawQr(L"Steam Store", modules_.empty() ? nullptr : modules_.data(), size_,
                  modules_.empty() ? L"Open this Steam page on another device." : L"Scan to open this game on Steam.",
                  std::wstring(url.begin(), url.end()), L"B  Back");
    }

private:
    uint32_t app_ = 0;
    ghstorelink::BrowserRequest request_;
    std::vector<uint8_t> modules_;
    int size_ = 0;
    bool attempted_ = false;
};
