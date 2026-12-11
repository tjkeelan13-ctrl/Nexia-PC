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
    int actionIndex = 0;
    uint32_t app = 0;
    bool owned = false;
    ULONGLONG nextStoreRequest = 0;
    std::shared_ptr<const ghstore::Page> page;
    GhTitleListing listing;
    std::unique_ptr<ghstore::Movie> movie;
    bool fullscreen = false;
    ULONGLONG nextFullscreenPaint = 0;
    std::shared_ptr<std::atomic<int>> browser;

    std::shared_ptr<LuiTransferJob> transfer;
    GhTitleTransfer tray;
    ULONGLONG nextTransferRefresh = 0;
    ghdownload::ProgressFrame lastFrame;
    std::wstring transferAction, transferNote, lastSpaceHint;
    bool canStop = false;
    unsigned waitingPosition = 0;

    bool Attach(const LauncherItem& it, uint32_t sourceApp) {
        Refresh(it);
        auto job = g_luiTransfer.Find(sourceApp);
        if (!job || job->signedOut.load()) return false;
        transfer = std::move(job);
        actionIndex = 0;
        nextTransferRefresh = 0;
        return true;
    }
    void UpdateTransfer(GhUiModalVM& vm) {
        const auto now = GetTickCount64();
        const auto frame = LuiDisplayTransfer(transfer, now);
        const int percent = ghdownload::PercentHundredths(frame.percent);
        tray.percent = static_cast<float>(frame.percent);
        if (!nextTransferRefresh || percent != ghdownload::PercentHundredths(lastFrame.percent) ||
            frame.files != lastFrame.files || frame.total != lastFrame.total) {
            tray.amount = ghdownload::PercentLabel(percent);
            if (frame.total) tray.amount += L"  ·  " + std::to_wstring(frame.files) + L"/" +
                                           std::to_wstring(frame.total) + L" files";
        }
        if (now >= nextTransferRefresh || lastFrame.state != frame.state || lastFrame.stopping != frame.stopping) {
            const auto [state, p] = transfer->Read();
            using ghdownload::Result;
            const bool active = state == Result::Queued || state == Result::Running;
            const bool stopping = active && transfer->stop.load();
            canStop = active && !stopping;
            waitingPosition = state == Result::Queued ? g_luiTransfer.WaitingPosition(transfer->app) : 0;
            transferAction = active ? L"Continue in background" : L"Back to library";
            switch (state) {
                case Result::Queued: tray.phase = LuiWaitingLabel(waitingPosition); break;
                case Result::Running: tray.phase = p.phase.empty() ? L"Installing" : p.phase; break;
                case Result::Installed: tray.phase = p.verify ? L"Files verified" : L"Installed"; break;
                case Result::Stopped: tray.phase = L"Stopped"; break;
                case Result::Failed: tray.phase = p.verify ? L"Verification failed" : L"Install failed"; break;
            }
            if (stopping) tray.phase = L"Stopping…";
            if (state == Result::Failed || state == Result::Stopped)
                transferAction = p.verify ? L"Retry verification" : L"Resume install";
            if (state == Result::Running && !stopping && p.phase == L"done") tray.phase = L"Finishing install";
            const auto rates = active ? LuiTransferRates(p) : ghdownload::Speeds{true,0,0,0};
            const wchar_t* sample = p.hasTransferMetrics ? L"Measuring…" : L"Unavailable";
            wchar_t network[48]{};
            if (p.hasTransferMetrics && rates.ready)
                swprintf(network, std::size(network), L"%.1f Mbps", rates.downloadMbps);
            tray.download = *network ? network : sample;
            tray.read = !p.hasDiskReadMetrics ? L"Unavailable" : rates.ready ? ghdownload::DiskRate(rates.readMBps) : sample;
            tray.write = p.hasTransferMetrics && rates.ready ? ghdownload::DiskRate(rates.writeMBps) : sample;
            transferNote.clear();
            if (state == Result::Failed || (state == Result::Running && p.phase == L"storage full"))
                transferNote = p.FailureHint();
            else if (p.hasTransferMetrics) {
                const auto& totals = p.speeds.Latest();
                transferNote = ghdownload::Amount(totals.networkBytes) + L" downloaded";
                if (p.hasDiskReadMetrics) transferNote += L"  ·  " + ghdownload::Amount(totals.diskReadBytes) + L" read";
                transferNote += L"  ·  " + ghdownload::Amount(totals.diskWriteBytes) + L" written";
                if (active && p.eta >= 0) transferNote += L"  ·  " + LuiEtaText(p.eta);
            }
            nextTransferRefresh = now + 125;
        }
        lastFrame = frame;
        vm.hasChip = false;
        vm.choiceCount = vm.hintCount = 0;
        vm.addChoice(transferAction.c_str());
        if (canStop) vm.addChoice(L"Stop download");
        vm.sel = canStop ? actionIndex : 0;
        vm.note.setElided(transferNote.c_str());
        vm.addHint(GH_GLYPH_UPDOWN, L"Scroll");
        if (canStop) {
            vm.addHint(GH_GLYPH_LEFTRIGHT, L"Choose action");
            if (waitingPosition > 1) vm.addHint(GH_GLYPH_Y, L"Download this next");
            vm.addHint(GH_GLYPH_X, L"Stop");
        }
        vm.addHint(GH_GLYPH_B, L"Back");
    }
    void Refresh(const LauncherItem& it) {
        const bool store = strcmp(it.source, "custom") && ghstore::Readable(it.app);
        if (app != it.app || owned != store) {
            *this = {};
            app = it.app;
            owned = store;
            // Opening a failed background install should explain why it stopped,
            // while preserving access to the normal title actions and options.
            if (it.blocked.empty() && (it.kind == LauncherItem::kAcquire || it.incomplete)) {
                if (auto prior = g_luiTransfer.Find(it.app); prior && !prior->signedOut.load()) {
                    const auto [state, progress] = prior->Read();
                    if (state == ghdownload::Result::Failed && progress.phase == L"storage full")
                        lastSpaceHint = L"Last check  ·  " + progress.FailureHint();
                }
            }
            if (owned) listing.description = L"Loading Steam store details…";
        }
        if (!owned || movie) return;
        const auto now = GetTickCount64();
        if (now >= nextStoreRequest) {
            ghstore::Request(app);
            nextStoreRequest = now + 60000;
        }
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
        if (!listing.credits.empty()) listing.credits += L"\n";
        if (page->saved) {
            listing.credits += L"Details saved on this Xbox";
            if (page->savedAge) {
                const auto days = *page->savedAge;
                if (!days) listing.credits += L"  ·  updated today";
                else if (days == 1) listing.credits += L"  ·  updated yesterday";
                else listing.credits += L"  ·  updated " + std::to_wstring(days) + L" days ago";
            }
        } else listing.credits += L"Latest details could not be saved on this Xbox";
        if (data.positive >= 0) {
            listing.rating = GhUtf8ToW(data.reviewLabel);
            if (!listing.rating.empty()) listing.rating += L"  ·  ";
            listing.rating += std::to_wstring(data.positive) + L"% positive";
            listing.ratingCount = std::to_wstring(data.reviewCount) + L" player reviews";
        }
        for (const auto& trailer : data.trailers) listing.trailers.push_back(GhUtf8ToW(trailer.name));
    }

    bool NeedsFullscreenPaint() const {
        // Decode callbacks wake the next normal UI tick; a quiet/paused movie
        // only needs periodic status updates. Pad input is still sampled normally.
        return GetTickCount64() >= nextFullscreenPaint || (movie && movie->FramePending());
    }
    bool Back() {
        if (!movie) return false;
        if (fullscreen) { fullscreen = false; return true; }
        movie.reset();
        browser.reset();
        return true;
    }
    void Move(int direction) {
        if (fullscreen) return;
        const int previous = scroll.index;
        scroll.Move(direction);
        if (scroll.index != previous) Back();
    }
    void Section(int direction) {
        const int previous = scroll.index;
        scroll.Section(direction);
        if (scroll.index != previous) Back();
    }
    bool Activate() {
        if (scroll.index == 0) return false; // Normal Play / Install / Resume handler.
        const int i = scroll.Current().trailer;
        if (!page || i < 0 || i >= static_cast<int>(page->details.trailers.size())) return true;
        switch (ghtrailer::Select(bool(movie), movie && movie->Failed(), movie && movie->Ended(), fullscreen)) {
        case ghtrailer::Action::Store:
            if (browser->exchange(2) != 2) LuiOpenStorePage(app, browser);
            break;
        case ghtrailer::Action::Start:
            browser = std::make_shared<std::atomic<int>>(0);
            movie = std::make_unique<ghstore::Movie>(page->details.trailers[i].url);
            break;
        case ghtrailer::Action::Fullscreen:
            fullscreen = true;
            nextFullscreenPaint = 0;
            break;
        case ghtrailer::Action::Toggle: movie->Toggle(); break;
        }
        return true;
    }
    void Draw(const LauncherItem& it, GhUiModalVM& vm) {
        Refresh(it);
        GhTitleVideo video;
        if (movie) {
            movie->Update();
            video.trailer = scroll.Current().trailer;
            video.time = movie->ClockLabel().c_str();
            video.canSkip = movie->CanSkip();
            if (movie->Failed()) {
                video.action = L"Open Steam store";
                video.status = browser->load() < 0 ? L"Browser unavailable" : L"Playback unavailable";
            } else {
                video.status = L"Opening trailer…";
                video.action = movie->Ended() ? L"Replay" : !fullscreen ? L"Fullscreen" : movie->paused ? L"Resume" : L"Pause";
                if (movie->HasFrame()) {
                    video.context = movie.get();
                    video.draw = [](void* m, const D2D1_RECT_F& box) { static_cast<ghstore::Movie*>(m)->Draw(box); };
                }
            }
        }
        if (fullscreen) {
            nextFullscreenPaint = GetTickCount64() + 250;
            GhUiFullscreenTrailer(video);
            return;
        }
        if (transfer) UpdateTransfer(vm);
        else if (!lastSpaceHint.empty()) vm.note.setElided(lastSpaceHint.c_str());
        GhUiGamePage(vm, listing, scroll, video, true, transfer ? &tray : nullptr);
    }
};
