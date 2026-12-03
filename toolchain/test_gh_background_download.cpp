#include "gh_background_download.h"
#include <cassert>
#include <chrono>
#include <future>
#include <string>

using namespace std::chrono_literals;
using namespace ghdownload;

static void waitFor(const auto& job, Result expected) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (job->Running() && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    assert(job->Read().first == expected);
}

int main() {
    const std::string hash(64, 'a');
    std::string_view account;
    uint32_t app;
    const auto ticket = hash + "\n4294967295";
    assert(ParseTicket(ticket, account, app) && account == hash && app == UINT32_MAX);
    for (const char* invalid : {"", "0", "0001", "4294967296", "-9", "4\n", "7/1", " 1"})
        assert(!ParseTicket(hash + "\n" + invalid, account, app));
    assert(!ParseTicket(std::string(64, 'z') + "\n7", account, app));

    BackgroundDownload<int> transfer;
    std::promise<void> ready, release;
    auto finish = release.get_future();
    auto task = [&](auto& job) {
        job.Update([](int& progress) { progress = 25; });
        ready.set_value();
        finish.wait();
        return !job.stop.load();
    };
    assert(transfer.Start(7, false, 0, task));
    assert(!transfer.Current()->metadataFinished.load());
    assert(ready.get_future().wait_for(5s) == std::future_status::ready);
    auto job = transfer.Current();
    assert(job->Read().second == 25 && transfer.Active(7) && !transfer.Active(8));
    assert(!transfer.Start(8, false, 0, [](auto&) { return true; }));
    job->stop = true;
    release.set_value();
    waitFor(job, Result::Stopped);

    assert(transfer.Start(7, true, 25, [](auto& job) {
        assert(job.fast);
        job.Update([](int& value){ assert(value == 25); value = 100; });
        job.stop = true; // File committed before a late cancel reaches the worker.
        return true;
    }));
    waitFor(transfer.Current(), Result::Installed);
    assert(transfer.Current()->Read().second == 100);
    assert(transfer.Start(8, false, 0, [](auto&) -> bool { throw 1; }));
    waitFor(transfer.Current(), Result::Failed);
}
