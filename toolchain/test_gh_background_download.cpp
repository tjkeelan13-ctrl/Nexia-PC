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

static void testSteamSessions() {
    std::timed_mutex sessions;
    std::unique_lock first(sessions);
    std::promise<void> waiting;
    auto second = std::async(std::launch::async, [&] {
        std::unique_lock session(sessions, std::defer_lock);
        bool announced = false;
        return WaitForSession(session, [&] {
            if (!announced) { waiting.set_value(); announced = true; }
            std::this_thread::yield();
            return true;
        });
    });
    assert(waiting.get_future().wait_for(5s) == std::future_status::ready);
    assert(second.wait_for(0ms) != std::future_status::ready);
    auto cancelled = std::async(std::launch::async, [&] {
        std::unique_lock session(sessions, std::defer_lock);
        return WaitForSession(session, [] { return false; });
    });
    assert(!cancelled.get());
    first.unlock(); // manifests ready, this game's CDN worker can carry on without the lease
    assert(second.get());
}

int main() {
    testSteamSessions();
    const std::string hash(64, 'a');
    std::string_view account;
    uint32_t app;
    const auto ticket = hash + "\n4294967295";
    bool verify = false;
    assert(ParseTicket(ticket + "\nverify", account, app, verify) && verify && account == hash && app == UINT32_MAX);
    assert(ParseTicket(ticket, account, app, verify) && !verify && account == hash && app == UINT32_MAX);
    for (const char* invalid : {"", "0", "0001", "4294967296", "-9", "4\n", "7/1", " 1"})
        assert(!ParseTicket(hash + "\n" + invalid, account, app, verify));
    assert(!ParseTicket(std::string(64, 'z') + "\n7", account, app, verify));

    BackgroundDownload<int> transfer;
    std::promise<void> readyA, readyB, readyC, releaseA, releaseB, releaseC;
    std::atomic<unsigned> settled{0};
    auto task = [](int value, std::promise<void>& ready, std::promise<void>& release) {
        return [value, &ready, &release](auto& job) {
            job.Update([value](int& progress) { progress = value; });
            ready.set_value();
            assert(release.get_future().wait_for(5s) == std::future_status::ready);
            return !job.stop.load();
        };
    };
    assert(transfer.Start(7, false, 0, task(25, readyA, releaseA), [&] { ++settled; }));
    assert(transfer.Start(8, true, 0, task(42, readyB, releaseB), [&] { ++settled; }));
    assert(readyA.get_future().wait_for(5s) == std::future_status::ready);
    assert(readyB.get_future().wait_for(5s) == std::future_status::ready);
    auto a = transfer.Find(7), b = transfer.Find(8);
    assert(a->Read().second == 25 && !a->fast && b->Read().second == 42 && b->fast);
    assert(transfer.Start(9, false, 0, task(93, readyC, releaseC), [&] { ++settled; }));
    auto c = transfer.Find(9);
    assert(c->Status() == Result::Queued && transfer.Active(9));
    assert(!transfer.Start(9, false, 0, [](auto&) { return true; }));
    for (uint32_t id = 10; id < 7 + transfer.MaxPending; ++id)
        assert(transfer.Start(id, false, 0, [](auto&) { assert(false); return false; }, [&] { ++settled; }));
    assert(transfer.Full() && !transfer.Start(100, false, 0, [](auto&) { return true; }));
    for (uint32_t id = 10; id < 7 + transfer.MaxPending; ++id) {
        transfer.Cancel(id);
        assert(transfer.Find(id)->Status() == Result::Stopped);
    }
    transfer.Cancel(8);
    releaseB.set_value();
    waitFor(b, Result::Stopped);
    assert(readyC.get_future().wait_for(5s) == std::future_status::ready);
    assert(c->Read().second == 93 && a->Status() == Result::Running && !a->stop);
    const auto before = transfer.Revision();
    releaseC.set_value();
    waitFor(c, Result::Installed);
    assert(transfer.Revision() > before);
    releaseA.set_value();
    waitFor(a, Result::Installed);
    assert(!transfer.Active() && settled == transfer.MaxPending);
    assert(transfer.Start(8, true, 42, [](auto& job) {
        job.Update([](int& value) { assert(value == 42); value = 100; });
        job.stop = true; // A successful commit wins a simultaneous cancel.
        return true;
    }));
    waitFor(transfer.Find(8), Result::Installed);
    assert(transfer.Find(8)->Read().second == 100 && b->Status() == Result::Stopped);
    assert(transfer.Start(9, false, 0, [](auto&) -> bool { throw 1; }));
    waitFor(transfer.Find(9), Result::Failed);
}
