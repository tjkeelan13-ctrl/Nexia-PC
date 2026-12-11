// Experimental dashboard tool. The RAII owners release all VA and delete the
// single-use backing file on normal exit, cancellation and process teardown.
#pragma once
#include "gh_memory_experiment_win.h"
#include "gh_memory_experiment_menu.h"
#include "gh_memory_report_io.h"
#include <thread>
#include <mutex>

namespace ghmemexp {
struct ConsoleJob {
    std::mutex mutex;
    Result result{};
    bool done = false, saved = false;
};
inline void RunOnConsole(std::stop_token stop, ConsoleJob& job, uint64_t target) noexcept
{
    Result result;
    result.target = target;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
        const uint64_t before = GhBillAppUsedRaw();
        uint64_t high = before, limit = GhBillAppLimitRaw();
        ConsoleStorage storage(kDevRoot);
        result.state = storage.Open(target);
        if (result.state == State::Writing) {
            ULONGLONG nextPublish = 0, nextSpaceCheck = 0;
            result = Run(target, storage, [&](Result& r, bool resident) {
                if (stop.stop_requested()) return State::Cancelled;
                const ULONGLONG now = GetTickCount64();
                // Sample while the window is still committed. Avoid charging a
                // system memory or free-space query to each individual page.
                if (resident && now >= nextPublish) {
                    const uint64_t used = GhBillAppUsedRaw();
                    high = (std::max)(high, used);
                    limit = GhBillAppLimitRaw();
                    if (limit && used && (used >= limit || limit - used < 64 * MiB)) return State::Memory;
                    std::lock_guard lock(job.mutex);
                    job.result = r;
                    nextPublish = now + 100;
                }
                if (r.state == State::Writing && now >= nextSpaceCheck) {
                    const State space = storage.CheckSpace(BackingLimit(target) - r.written);
                    if (space != State::Writing) return space;
                    nextSpaceCheck = now + 1000;
                }
                return r.state;
            });
            result.appBefore = before;
            result.appHigh = high;
            result.appLimit = limit;
        }
    } catch (...) { result.state = State::Memory; }
    bool saved = false;
    try {
        saved = ghrepo::WriteFileAtomic(std::wstring(kLocalState) + L"NexiaMemoryExperiment.json", Json(result));
    } catch (...) {}
    if (saved) ghmemreport::LoadSaved();
    std::lock_guard lock(job.mutex);
    job.result = result;
    job.saved = saved;
    job.done = true;
}

inline const wchar_t* DisplayStatus(State state)
{
    switch (state) {
        case State::Verified: return L"Every restored page matched";
        case State::Cancelled: return L"Experiment cancelled";
        case State::Space: return L"Insufficient developer-drive space";
        case State::Storage: return L"Developer storage unavailable";
        case State::Memory: return L"Memory reservation or headroom unavailable";
        case State::Read: return L"Backing file read failed";
        case State::Write: return L"Backing file write failed";
        case State::Integrity: return L"Restored data failed verification";
        default: return L"Experiment unavailable";
    }
}
} // namespace ghmemexp

static void LuiMemoryExperiment()
{
    using namespace ghmemexp;
    if (!LuiInit()) return;
    ConsoleJob job;
    std::jthread worker;
    ghinput::MenuController nav;
    TestMenu menu;
    bool measurements = false;
    for (;;) {
        const WORD pressed = LuiMenuPressed(nav);
        Result result;
        bool done, saved;
        {
            std::lock_guard lock(job.mutex);
            result = job.result;
            done = job.done;
            saved = job.saved;
        }
        if (pressed & XINPUT_GAMEPAD_B) {
            if (!worker.joinable() || done) return;
            worker.request_stop();
        }
        const int tabStep = int(bool(pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER)) -
                            int(bool(pressed & XINPUT_GAMEPAD_LEFT_SHOULDER));
        uint64_t requested = 0;
        if (!worker.joinable() && !done) requested = menu.Input(pressed, tabStep);
        const uint64_t reportTarget = done ? result.target : menu.target;
        const bool showReport = (done && saved) || !worker.joinable();
        const auto report = showReport ? ghmemreport::View(reportTarget) : ghmemreport::Display{};
        if (report.canSend && (pressed & XINPUT_GAMEPAD_Y)) {
            LuiDashboardSound(ghdashsound::Cue::Select);
            ghmemreport::LoadSaved(true, reportTarget);
        }
        if (done && (tabStep || (pressed & XINPUT_GAMEPAD_X))) measurements = !measurements;
        if (requested) {
            result.target = requested;
            job.result = result;
            try { worker = std::jthread(RunOnConsole, std::ref(job), requested); }
            catch (...) { job.result.state = State::Memory; job.done = true; continue; }
        }
        g_lui.dc->BeginDraw();
        if (!done && !worker.joinable()) {
            GhUiMessageVM vm;
            vm.chrome.title.set(L"Memory experiment");
            vm.heading.set(L"Test file-backed memory");
            vm.body.set(L"Write synthetic pages, release them from RAM and verify them on readback. "
                        L"The quick test covers 128 MiB. The full test covers 6 GiB and needs 768 MiB free on the development drive. "
                        L"Auto reports share experiment measurements with the private Nexia inbox for three days.");
            vm.chrome.addTab(L"Quick test");
            vm.chrome.addTab(L"Full test");
            vm.chrome.tab = menu.target == FullBytes ? 1 : 0;
            const std::wstring label = menu.target == QuickBytes ? L"Quick test  ·  " : L"Full test  ·  ";
            vm.chrome.status.set((label + (report.text.empty() ? L"No saved result" : report.text)).c_str());
            vm.chrome.addHint(GH_GLYPH_LEFTRIGHT, L"Choose test");
            if (report.canSend) vm.chrome.addHint(GH_GLYPH_Y, L"Send saved result");
            vm.chrome.addHint(GH_GLYPH_A, L"Run selected test");
            vm.chrome.addHint(GH_GLYPH_B, L"Back");
            GhUiPageMessage(vm);
        } else {
            GhUiProgressVM vm;
            vm.transferMetricsLayout = true;
            vm.chrome.title.set(L"Memory experiment");
            const bool stopping = worker.joinable() && worker.get_stop_token().stop_requested();
            vm.heading.set(done ? DisplayStatus(result.state) : stopping ? L"Cancelling" :
                           result.state == State::Reading ? L"Restoring pages" : L"Evicting pages");
            auto mib = [](uint64_t n) { return std::to_wstring(n / MiB); };
            const auto size = mib(result.target) + L" MiB test  ·  " + mib(result.verified) + L" MiB verified";
            vm.detail.set(size.c_str());
            if (result.target) vm.frac = float(double(result.evicted + result.verified) / double(2 * result.target));
            const auto ram = L"Peak committed window  " + mib(result.peakCommitted) + L" MiB";
            const auto disk = L"File I/O  " + mib(result.written) + L" MiB written  ·  " + mib(result.read) + L" MiB read";
            if (measurements) {
                const auto budget = result.appLimit
                    ? L"Sampled app usage / limit  " + mib(result.appHigh) + L" / " + mib(result.appLimit) + L" MiB"
                    : std::wstring(L"App memory budget unavailable");
                const auto pages = L"LZ4 / raw pages  " + std::to_wstring(result.lz4Pages) + L" / " + std::to_wstring(result.rawPages);
                const auto timings = L"Evict / restore  " + std::to_wstring(result.writeMs) + L" / " + std::to_wstring(result.readMs) + L" ms";
                vm.addLine(budget.c_str());
                vm.addLine(pages.c_str());
                vm.addLine(timings.c_str());
            } else {
                vm.addLine(ram.c_str());
                vm.addLine(disk.c_str());
                if (done) vm.addLine(saved ? L"Saved to LocalState/NexiaMemoryExperiment.json" : L"Local result file unavailable");
            }
            if (done && saved) {
                vm.chrome.status.set(report.text.c_str());
                if (report.canSend) vm.chrome.addHint(GH_GLYPH_Y, L"Send result");
            }
            if (done) {
                vm.chrome.addTab(L"Summary");
                vm.chrome.addTab(L"Measurements");
                vm.chrome.tab = measurements ? 1 : 0;
                vm.chrome.addHint(GH_GLYPH_LB, L"Previous tab");
                vm.chrome.addHint(GH_GLYPH_RB, L"Next tab");
            }
            vm.chrome.addHint(GH_GLYPH_B, done ? L"Back" : L"Cancel");
            GhUiPageProgress(vm);
        }
        g_lui.dc->EndDraw();
        LuiPresent();
        Sleep(16);
    }
}
