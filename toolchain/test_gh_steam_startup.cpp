#include "gh_steam_library_source.h"
#include "gh_steam_game_login.h"
#include "cm_saved_login.h"
#include "gh_console_signin_policy.h"
#include "cm_owned_library.h"
#include "test_gh_cached_login.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>

#if defined(NDEBUG)
#error Run this regression with assertions enabled.
#endif

static void CheckConsoleRecovery() {
    using namespace ghconsolelogin;
    assert(CanSignOut(Result::Unsupported, false));
    assert(!CanSignOut(Result::Unsupported, true));
    assert(!CanSignOut(Result::Unavailable, false) && !CanSignOut(Result::Unavailable, true));
    assert(CanSignOut(Result::Done, true) && CanSignOut(Result::Absent, true));
    assert(NeedsRecoveryAttention(Result::Unavailable, false, false));
    assert(NeedsRecoveryAttention(Result::Unsupported, true, false));
    assert(!NeedsRecoveryAttention(Result::Unsupported, false, false));
    assert(!NeedsRecoveryAttention(Result::Unavailable, true, true));
    assert(SignInFor(Result::Done, true, false) == SignInRoute::OpenLocal);
    assert(SignInFor(Result::Done, false, false) == SignInRoute::ScanOrKeep);
    for (const auto state : {Result::Absent, Result::Unsupported, Result::Unavailable, Result::QrRequired})
        assert(SignInFor(state, false, false) == SignInRoute::Scan);
    assert(SignInFor(Result::QrRequired, true, false) == SignInRoute::Scan);
    assert(SignInFor(Result::Unavailable, true, false) == SignInRoute::OpenLocal);
    assert(SignInFor(Result::Done, true, true) == SignInRoute::Scan);
    assert(SignInFor(Result::Done, false, true) == SignInRoute::Scan);
}

static GhAddonApi makeProvider() {
    GhAddonApi api{};
    api.size = sizeof(api);
    api.abi = GH_ADDON_ABI;
    api.id = "steam";
    api.service = "steam-runtime";
    api.signIn = [](wchar_t*, uint32_t) { return 0; };
    api.enumerate = [](void*, void(*)(void*, const GhAddonRow*)) {};
    api.acquire = [](const GhAddonRow*, int) { return 0; };
    api.account = [](wchar_t*, uint32_t) -> uint32_t { return 0; };
    api.signOut = [] { return 0; };
    return api;
}

static void checkReinstallQr() {
    using namespace ghsteamlib;
    using ghconsolelogin::SignInRoute;
    auto api = makeProvider();
    wchar_t label[128]{};
    bool kept = false;
    api.beginLibrarySession = [](wchar_t*, uint32_t, int renew) { return renew ? 0 : 1; };
    api.renewLibrarySession = [](wchar_t*, uint32_t) { return 0; }; // B
    assert(!CanKeepRecovered(api));
    assert(!StartLibrary(api, SignInRoute::ScanOrKeep, label, 128, kept) && !kept);
    api.account = [](wchar_t* buf, uint32_t) -> uint32_t { buf[0] = L'a'; return 1; };
    assert(CanKeepRecovered(api));
    assert(StartLibrary(api, SignInRoute::ScanOrKeep, label, 128, kept) == 1 && kept);
    assert(StartLibrary(api, SignInRoute::OpenLocal, label, 128, kept) == 1 && !kept);
    assert(!StartLibrary(api, SignInRoute::Scan, label, 128, kept) && !kept);
    // Failure is distinct from pressing B. A replacement with an unreadable
    // cache has already committed a new account and cannot use the old one.
    api.renewLibrarySession = [](wchar_t* buf, uint32_t) { buf[0] = L'!'; return 0; };
    assert(!StartLibrary(api, SignInRoute::ScanOrKeep, label, 128, kept) && !kept && label[0] == L'!');
    api.renewLibrarySession = [](wchar_t*, uint32_t) { return -1; };
    assert(StartLibrary(api, SignInRoute::ScanOrKeep, label, 128, kept) == -1 && !kept);
    api.renewLibrarySession = [](wchar_t*, uint32_t) { return 1; };
    assert(StartLibrary(api, SignInRoute::ScanOrKeep, label, 128, kept) == 1 && !kept);
}

static void checkSteamPackagesAndPlay() {
    using namespace ghsteamlib;
    struct Row {
        std::string id{}, type{}, name{}, inst{}, repo{};
        bool steam{}, library{};
        int addon = -1;
    };
    std::vector<Row> rows;
    assert(MergePackageRows(rows, false, -1) == -1 && rows.empty());
    assert(MergePackageRows(rows, true, 2) == 0);
    assert(rows.size() == 1 && rows[0].name == "Steam" && rows[0].addon == 2);
    assert(rows[0].id == "steam-runtime" && rows[0].library && rows[0].inst.empty());
    rows = {{"other", "addon", "Other"}, {"steam", "addon"}, {"steam-runtime", "addon", "Runtime", "1", "2"},
            {"steam-library", "addon"}, {"steam", "theme", "Keep"}};
    assert(MergePackageRows(rows, true, 1) == 1 && rows.size() == 3);
    const auto& unified = rows[1];
    assert(unified.steam && unified.library && unified.addon == 1 && unified.name == "Steam");
    assert(unified.inst == "1" && unified.repo == "2");
    assert(rows[2].name == "Keep" && !rows[2].steam);
    assert(MergePackageRows(rows, false, -1) == 1 && !rows[1].library && rows[1].addon == -1);
    assert(CheckPlay(false, false, false, false) == RuntimeRoute::Play);
    assert(CheckPlay(true, false, false, false) == RuntimeRoute::OfferInstall);
    assert(CheckPlay(true, true, false, false) == RuntimeRoute::RequireInstall);
    assert(CheckPlay(false, true, false, false) == RuntimeRoute::RequireInstall);
    assert(CheckPlay(true, true, true, false) == RuntimeRoute::Play);
    assert(CheckPlay(true, false, true, false) == RuntimeRoute::Play);
    assert(CheckPlay(true, true, true, true) == RuntimeRoute::Restart);
    assert(CheckPlay(true, false, false, true) == RuntimeRoute::Restart);
    assert(CheckPlay(true, false, false, true, false, true) == RuntimeRoute::RequireInstall);
    assert(CheckPlay(true, true, false, true, false, true) == RuntimeRoute::RequireInstall);
    assert(CheckPlay(true, false, false, false, false, true) == RuntimeRoute::OfferInstall);
    assert(CheckPlay(true, true, true, false, true) == RuntimeRoute::LoginUnavailable);
    assert(CheckPlay(true, true, true, true, true) == RuntimeRoute::Restart);
    assert(RestartForPlay(false, false) == RestartAction::Automatic);
    assert(RestartForPlay(false, true) == RestartAction::WaitForDownloads);
    assert(RestartForPlay(true, false) == RestartAction::Manual);
    assert(RestartForPlay(true, true) == RestartAction::WaitForDownloads);
    assert(RuntimePathKey(LR"(\\?\D:\cache\steam\)") == RuntimePathKey(L"D:/cache/steam"));
    assert(RuntimePathKey(LR"(D:\cache\steam-new)") != RuntimePathKey(L"D:/cache/steam"));
    assert(RuntimePathKey(LR"(\\?\UNC\server\share)") != RuntimePathKey(L"D:/server/share"));
    assert(!CanPlayOffline(RuntimeRoute::LoginUnavailable, true));
    assert(CanPlayOffline(RuntimeRoute::LoginUnavailable, false));
    assert(CanPlayOffline(RuntimeRoute::OfferInstall, false));
    assert(!CanPlayOffline(RuntimeRoute::Restart, false));
}

static void checkProviderSelection() {
    using namespace ghsteamlib;
    const auto provider = makeProvider();
    assert(ShouldLoadBundled(nullptr));
    assert(!ShouldLoadBundled(&provider));
    assert(std::strcmp(provider.service, "steam-runtime") == 0);
    auto bundled = provider;
    assert(ConfigureBundledApi(bundled));
    assert(!bundled.service && bundled.signIn && bundled.account && bundled.signOut);

    auto checkInvalid = [&](auto breakProvider) {
        auto invalid = provider;
        breakProvider(invalid);
        assert(ShouldLoadBundled(&invalid));
        assert(!ConfigureBundledApi(invalid));
    };
    checkInvalid([](auto& a) { a.id = "other"; });
    checkInvalid([](auto& a) { a.id = nullptr; });
    checkInvalid([](auto& a) { ++a.abi; });
    checkInvalid([](auto& a) { a.size = offsetof(GhAddonApi, signIn); });
    checkInvalid([](auto& a) { a.signIn = nullptr; });
    checkInvalid([](auto& a) { a.acquire = nullptr; });
    checkInvalid([](auto& a) { a.enumerate = nullptr; });
    auto old = provider;
    old.size = offsetof(GhAddonApi, account);
    assert(!ShouldLoadBundled(&old));
    assert(!ConfigureBundledApi(old));
    auto noAccount = provider;
    noAccount.account = nullptr;
    assert(!ConfigureBundledApi(noAccount));
    auto noSignOut = provider;
    noSignOut.signOut = nullptr;
    assert(!ConfigureBundledApi(noSignOut));
}

static GhAddonApi packagedTransfer;
static unsigned transferLoads = 0;
static const GhAddonApi* loadTestTransfer()
{
    ++transferLoads;
    return &packagedTransfer;
}

static void checkGameTransfers()
{
    using ghsteamlib::FastDownloadsEnabled;
    assert(FastDownloadsEnabled(true, true, {}));
    assert(!FastDownloadsEnabled(false, true, {}));
    assert(!FastDownloadsEnabled(true, false, "0"));
    assert(!FastDownloadsEnabled(true, false, {}));
    assert(!FastDownloadsEnabled(true, false, "invalid"));
    assert(FastDownloadsEnabled(false, false, " 1\n"));

    auto installed = makeProvider();
    installed.account = [](wchar_t* label, uint32_t) -> uint32_t { label[0] = L'a'; return 1; };
    packagedTransfer = installed;
    assert(ghsteamlib::ConfigureBundledApi(packagedTransfer));
    packagedTransfer.parallelGameDownloads = 1;
    packagedTransfer.reportsDownloadIo = 1;
    packagedTransfer.acquireCancels = 1;

    auto chosen = [&](const char* package, bool fast) {
        return &ghsteamlib::GameTransfer(installed, package, fast, loadTestTransfer);
    };
    assert(chosen("steam-runtime", false) == &installed);
    assert(chosen("unrelated", true) == &installed);
    installed.parallelGameDownloads = 1;
    installed.reportsDownloadIo = 1;
    assert(chosen("steam-runtime", true) == &installed);
    installed.parallelGameDownloads = 0;
    installed.reportsDownloadIo = 0;
    installed.service = nullptr;
    assert(chosen("steam-runtime", true) == &installed);
    installed.service = "steam-runtime";
    assert(transferLoads == 0);

    // The previous parallel downloader reported only network and write bytes.
    installed.size = offsetof(GhAddonApi, reportsDownloadIo);
    installed.parallelGameDownloads = 1;
    installed.reportsDownloadIo = 1;
    assert(chosen("steam-runtime", true) == &packagedTransfer);
    assert(chosen("steam-runtime", false) == &installed);
    packagedTransfer.reportsDownloadIo = 0;
    assert(chosen("steam-runtime", true) == &installed);
    packagedTransfer.reportsDownloadIo = 1;

    // Simulate an old upstream binary. Bytes beyond its struct are not capabilities.
    installed.size = offsetof(GhAddonApi, parallelGameDownloads);
    installed.parallelGameDownloads = 1;
    assert(chosen("steam", true) == &packagedTransfer);
    assert(chosen("steam-runtime", true) == &packagedTransfer);
    assert(std::strcmp(installed.service, "steam-runtime") == 0);
    assert(!GH_ADDON_HAS(&installed, acquireCancels) && GH_ADDON_HAS(&packagedTransfer, acquireCancels));
    packagedTransfer.parallelGameDownloads = 0;
    assert(chosen("steam-runtime", true) == &installed);
    packagedTransfer.parallelGameDownloads = 1;
    packagedTransfer.acquireCancels = 0;
    assert(chosen("steam-runtime", true) == &installed);
    packagedTransfer.acquireCancels = 1;
    packagedTransfer.account = [](wchar_t* label, uint32_t) -> uint32_t { label[0] = L'b'; return 1; };
    assert(chosen("steam-runtime", true) == &installed);
    installed.account = [](wchar_t*, uint32_t) -> uint32_t { return 0; };
    assert(chosen("steam-runtime", true) == &installed);
    assert(&ghsteamlib::GameTransfer(installed, "steam-runtime", true,
                                     []() -> const GhAddonApi* { return nullptr; }) == &installed);
}

static void checkLibraryMembership() {
    GhAddonRow row{};
    row.kind = GH_ROW_ACQUIRE;
    row.app = 42;
    // No artwork or playtime is needed to display an account-reported row.
    assert(ghsteamlib::IsOwnedRow("steam", true, row));
    assert(!ghsteamlib::IsOwnedRow("steam", false, row));
    assert(!ghsteamlib::IsOwnedRow("sample", true, row));
    assert(!ghsteamlib::IsOwnedRow("titles", true, row));
    row.kind = GH_ROW_INFO;
    assert(!ghsteamlib::IsOwnedRow("steam", true, row));
    row.kind = GH_ROW_ACQUIRE;
    row.app = 0;
    assert(!ghsteamlib::IsOwnedRow("steam", true, row));

    constexpr std::string_view rows = "42\tExample game\t0\t0\t0\n";
    const auto snapshot = ghdl::owned_library_header(12) + std::string(rows);
    assert(ghdl::cached_library_rows(12, snapshot) == rows);
    assert(ghdl::cached_library_rows(1, snapshot).empty());
    assert(ghdl::cached_library_rows(123, snapshot).empty());
    assert(ghdl::cached_library_rows(0, snapshot).empty());
    assert(ghdl::cached_library_rows(12, rows).empty());
    assert(ghdl::cached_library_rows(12, ghdl::owned_library_header(12)).empty());
    assert(ghdl::can_keep_library_snapshot(12, snapshot, {42, 45}));
    assert(!ghdl::can_keep_library_snapshot(12, snapshot, {45}));
    assert(!ghdl::can_keep_library_snapshot(13, snapshot, {42}));
    assert(!ghdl::can_keep_library_snapshot(0, ghdl::owned_library_header(0), {}));
    assert(ghdl::can_keep_library_snapshot(12, ghdl::owned_library_header(12), {}));
    for (auto invalid : {"4x\tgame\n", "0\tzero\n", "4294967298\ttoo big\n", "42\tpartial"})
        assert(!ghdl::can_keep_library_snapshot(12, ghdl::owned_library_header(12) + invalid, {42}));
}

static void checkBackgroundLibraryRefresh()
{
    assert(ghdl::library_refresh_result(0) == 0 && ghdl::library_refresh_result(-2) == -2);
    for (int transient : {-1, -3, -10}) assert(ghdl::library_refresh_result(transient) == -1);
    auto api = makeProvider();
    assert(!ghsteamlib::CanRefreshLibrary(api));
    api.beginLibrarySession = [](wchar_t*, uint32_t, int) { return 1; };
    api.refreshLibrary = [] { return 0; };
    assert(ghsteamlib::CanRefreshLibrary(api));
    api.size = offsetof(GhAddonApi, refreshLibrary);
    assert(!ghsteamlib::CanRefreshLibrary(api));

    std::timed_mutex metadata;
    std::atomic<unsigned> generation{1};
    ghsteamlib::LibraryRefresh stale;
    stale.generation = 1;
    std::unique_lock occupied(metadata);
    std::thread worker([&] {
        stale.Run(metadata, generation, [] { assert(false); return 0; });
    });
    assert(!stale.done);
    ++generation;
    occupied.unlock();
    worker.join();
    assert(stale.done && stale.result == -1);
    ghsteamlib::LibraryRefresh fresh;
    fresh.generation = 2;
    std::thread update([&] { fresh.Run(metadata, generation, [] { return -2; }); });
    update.join();
    assert(fresh.done && fresh.result == -2);

    using namespace std::chrono_literals;
    using Refresh = ghsteamlib::LibraryRefresh;
    assert(Refresh::NextDelay(Refresh::FirstRetry) == 10s);
    assert(Refresh::NextDelay(160s) == 300s && Refresh::NextDelay(300s) == 300s);
    auto await = [](const auto& predicate) {
        const auto deadline = std::chrono::steady_clock::now() + 3s;
        while (!predicate()) {
            assert(std::chrono::steady_clock::now() < deadline);
            std::this_thread::sleep_for(1ms);
        }
    };

    // A console left offline retries without a UI tick or a manual sign-in.
    std::atomic<int> tries{0};
    Refresh automatic;
    automatic.generation = generation.load();
    std::thread reconnect([&] {
        automatic.Run(metadata, generation, [&] { return ++tries < 3 ? -1 : 0; }, 2ms);
    });
    await([&] { return automatic.done.load(); });
    reconnect.join();
    assert(tries == 3 && automatic.result == 0);

    // Manual retry interrupts the sleep; neither the worker nor its timer
    // holds the metadata lease used by game launch and background downloads.
    Refresh manual;
    manual.generation = generation.load();
    tries = 0;
    std::thread retry([&] {
        manual.Run(metadata, generation, [&] { return ++tries == 1 ? -1 : -3; });
    });
    await([&] { return manual.waiting.load(); });
    assert(metadata.try_lock());
    manual.RetryNow();
    manual.RetryNow();
    metadata.unlock();
    await([&] { return manual.done.load(); });
    retry.join();
    assert(tries == 2 && manual.result == -3); // account changes end the old worker

    Refresh signedOut;
    signedOut.generation = generation.load();
    tries = 0;
    std::thread stopped([&] { signedOut.Run(metadata, generation, [&] { ++tries; return -1; }); });
    await([&] { return signedOut.waiting.load(); });
    ++generation;
    signedOut.Cancel();
    await([&] { return signedOut.done.load(); });
    stopped.join();
    assert(tries == 1); // old retry cannot fetch the next player's library

}

static void checkGameLoginWait() {
    using namespace std::chrono_literals;
    using namespace ghsteamlogin;
    assert(AccountRenewal(Phase::TimedOut, Phase::SigningIn, Stage::Confirming, false, true) == RenewAction::WorkerRunning);
    assert(AccountRenewal(Phase::Failed, Phase::Failed, Stage::ConfirmTimeout, true, true) == RenewAction::TransfersRunning);
    assert(AccountRenewal(Phase::Failed, Phase::Failed, Stage::ConfirmTimeout, false, true) == RenewAction::Offer);
    assert(AccountRenewal(Phase::Failed, Phase::Failed, Stage::ConfirmTimeout, false, false) == RenewAction::Unavailable);
    assert(AccountRenewal(Phase::Failed, Phase::Failed, Stage::AccountMismatch, false, true) == RenewAction::Unavailable);
    assert(AccountRenewal(Phase::TimedOut, Phase::Ready, Stage::Confirming, false, true) == RenewAction::Unavailable);

    static std::timed_mutex metadata;
    auto await = [](const auto& condition) {
        const auto until = Attempt::Clock::now() + 3s;
        while (!condition()) {
            assert(Attempt::Clock::now() < until);
            std::this_thread::sleep_for(1ms);
        }
    };

    // Both a queued cancellation and a busy timeout must leave the provider untouched.
    std::unique_lock occupied(metadata);
    auto neverStart = [](Attempt&) { assert(false); return Phase::Failed; };
    auto cancelled = Attempt::Start(metadata, neverStart);
    cancelled->CancelIfQueued();
    assert(cancelled->Status() == Phase::Cancelled);
    auto busy = Attempt::Start(metadata, neverStart, 0, 5ms);
    await([&] { return busy->Status() == Phase::Busy; });
    occupied.unlock();

    // The SDK can stall inside a foreign call. Back detaches the UI, and a
    // reopened game sees the same attempt; nobody else gets its metadata lease.
    std::atomic<int> starts{0};
    std::atomic<bool> release{false};
    auto slow = Attempt::Start(metadata, [&](Attempt& login) {
        ++starts;
        login.BridgeProgress(Stage::Reading);
        login.BridgeProgress(Stage::Confirming);
        while (!release) std::this_thread::sleep_for(1ms);
        login.BridgeProgress(Stage::Preparing);
        return Phase::Ready;
    }, 70, 1s, 70ms);
    await([&] { return slow->phase == Phase::SigningIn; });
    slow->CancelIfQueued();
    auto reopened = slow;
    await([&] { return reopened->Status() == Phase::TimedOut; });
    assert(!metadata.try_lock() && starts == 1 && reopened->app == 70 && reopened->stage == Stage::Confirming);
    assert(!OfferOffline(reopened->Status(), false, reopened->stage));
    assert(Retry(reopened->Status(), false, false) == RetryAction::Observe);
    assert(Retry(reopened->Status(), true, true) == RetryAction::WaitForInstalls);
    assert(Retry(reopened->Status(), true, false) == RetryAction::Restart);
    release = true;
    await([&] { return reopened->Status() == Phase::Ready; });
    assert(Retry(reopened->Status(), true, true) == RetryAction::Launch);
    assert(Retry(reopened->Status(), true, false) == RetryAction::Launch);
    assert(metadata.try_lock()); metadata.unlock();
    assert(starts == 1);

    using ghsession::Reason;
    assert(FailureReason(Phase::Ready, Stage::Preparing) == Reason::None);
    assert(FailureReason(Phase::Cancelled, Stage::Confirming) == Reason::None);
    assert(FailureReason(Phase::Busy, Stage::Connecting) == Reason::None);
    assert(FailureReason(Phase::TimedOut, Stage::Confirming) == Reason::SteamLoginConfirmation);
    assert(FailureReason(Phase::Failed, Stage::ConnectTimeout) == Reason::SteamLoginConnect);
    assert(FailureReason(Phase::Failed, Stage::LocalRecordChanged) == Reason::SteamLoginLocalRecord);
    assert(FailureReason(Phase::TimedOut, Stage::StartingEngine) == Reason::SteamLoginRuntime);
    assert(OfferOffline(Phase::Failed, false, Stage::ConnectTimeout));
    assert(!OfferOffline(Phase::Failed, true, Stage::ConnectTimeout));
    assert(!OfferOffline(Phase::Failed, false, Stage::AccountMismatch));
    auto failed = Attempt::Start(metadata, [](Attempt&) -> Phase { throw 1; });
    await([&] { return failed->Status() == Phase::Failed; });
    auto old = Attempt::Start(metadata, [](Attempt&) { return Phase::UpdateBridge; });
    await([&] { return old->Status() == Phase::UpdateBridge; });
}

static void checkSavedLoginResults() {
    CheckCachedGameBridge();
    for (int transient : {0, 2, 3, 6, 10, 15, 34, 63, 71, 84, 131}) assert(!ghdl::saved_login_needs_qr(transient));
    for (int rejected : {5, 26, 27, 77, 126}) assert(ghdl::saved_login_needs_qr(rejected));
}

#if defined(_WIN32)
#include <windows.h>

static unsigned frames = 0;

// The first callback happens before the add-on opens a Steam network session.
static int pressB(const wchar_t* title, const uint8_t* modules, int size,
                  const wchar_t*, const wchar_t* hint) {
    assert(++frames == 1);
    assert(std::wcscmp(title, L"Sign in to Steam") == 0);
    assert(!modules && size == 0 && std::wcsstr(hint, L"B to skip"));
    return 1;
}

int wmain(int argc, wchar_t** argv) {
    CheckConsoleRecovery();
    checkReinstallQr();
    checkLibraryMembership();
    checkSteamPackagesAndPlay();
    checkProviderSelection();
    checkGameTransfers();
    checkSavedLoginResults();
    checkGameLoginWait();
    checkBackgroundLibraryRefresh();
    assert(argc == 3);
    // Never read an existing user's desktop or console data.
    assert(CreateDirectoryW(argv[2], nullptr));
    // A library from a previous build/account must not surface when a new
    // user presses B without signing in. Use synthetic rows without credentials.
    const auto legacy = std::wstring(argv[2]) + L"\\gh_owned.txt";
    const auto scoped = std::wstring(argv[2]) + L"\\gh_owned_library.cache";
    auto seed = [](const std::wstring& path, const std::string& data) {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(file != INVALID_HANDLE_VALUE);
        DWORD written = 0;
        assert(WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr));
        assert(written == data.size() && CloseHandle(file));
    };
    auto contents = [](const std::wstring& path) {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        assert(file != INVALID_HANDLE_VALUE);
        char buffer[128]{};
        DWORD read = 0;
        assert(ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && CloseHandle(file));
        return std::string(buffer, read);
    };
    seed(legacy, "42\tOld library\n");
    seed(scoped, ghdl::owned_library_header(12) + "43\tOther account\n");
    HMODULE dll = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    assert(dll);
    auto init = reinterpret_cast<GhAddonInitFn>(GetProcAddress(dll, "GhAddonInit"));
    assert(init);
    GhHostApi host{};
    host.size = sizeof(host);
    host.abi = GH_ADDON_ABI;
    host.localState = argv[2];
    host.signInScreen = pressB;
    GhAddonApi api{};
    api.size = sizeof(api);
    assert(init(&host, GH_ADDON_ABI + 1, &api) != 0);
    api.size = offsetof(GhAddonApi, signIn) - 1;
    assert(init(&host, GH_ADDON_ABI, &api) != 0);
    api.size = sizeof(api);
    assert(init(&host, GH_ADDON_ABI, &api) == 0);
    assert(GH_ADDON_HAS(&api, reportsDownloadIo));
    assert(GH_ADDON_HAS(&api, backgroundGameDownloads));
    assert(GH_ADDON_HAS(&api, simultaneousGameDownloads));
    assert(ghsteamlib::ConfigureBundledApi(api));
    wchar_t label[128]{};
    assert(api.account(label, 128) == 0);
    assert(api.signIn(label, 128) == 0);
    assert(frames == 1 && std::wcsstr(label, L"skipped"));
    int rows = 0;
    api.enumerate(&rows, [](void* n, const GhAddonRow*) { ++*static_cast<int*>(n); });
    assert(rows == 0);
    assert(ghsteamlib::CanRefreshLibrary(api));
    const auto synthetic = std::wstring(argv[2]) + L"\\gh_cred.txt";
    seed(synthetic, "fixture\n12\nnot-a-valid-credential\n");
    host.status = [](const wchar_t*) { assert(false); }; // local startup must never display a network wait screen
    assert(api.beginLibrarySession(label, 128, 0) == 1 && frames == 1);
    uint32_t app = 0;
    api.enumerate(&app, [](void* p, const GhAddonRow* row) { assert(!*static_cast<uint32_t*>(p)); *static_cast<uint32_t*>(p) = row->app; });
    assert(contents(legacy) == "43\tOther account\n");
    assert(app == 43); // the test session's local snapshot, no network lookup
    // Keeping the matching runtime index locked against replacement simulates
    // a read-only projection. It must still allow a completely offline start.
    HANDLE readOnly = CreateFileW(legacy.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(readOnly != INVALID_HANDLE_VALUE);
    assert(api.beginLibrarySession(label, 128, 0) == 1 && frames == 1);
    assert(CloseHandle(readOnly));
    assert(GH_ADDON_HAS(&api, renewLibrarySession));
    frames = 0; // cancel the fresh QR at its first controller frame
    assert(api.renewLibrarySession(label, 128) == 0 && frames == 1);
    assert(api.account(label, 128) && std::wcscmp(label, L"fixture") == 0);
    bool kept = false;
    label[0] = 0;
    frames = 0;
    assert(ghsteamlib::CanKeepRecovered(api));
    assert(ghsteamlib::StartLibrary(api, ghconsolelogin::SignInRoute::ScanOrKeep, label, 128, kept) == 1);
    assert(kept && frames == 1);
    assert(contents(legacy) == "43\tOther account\n");
    app = 0;
    api.enumerate(&app, [](void* p, const GhAddonRow* row) { *static_cast<uint32_t*>(p) = row->app; });
    assert(app == 43); // cancelling preserved the actual provider's active rows
    assert(DeleteFileW(synthetic.c_str()));
    seed(synthetic, "second-fixture\n13\nnot-a-valid-credential\n");
    assert(api.beginLibrarySession(label, 128, 0) == 1 && frames == 1);
    assert(contents(legacy).empty());
    api.enumerate(nullptr, [](void*, const GhAddonRow*) { assert(false); }); // former account's rows cannot leak
    assert(DeleteFileW(synthetic.c_str()));
    assert(api.refreshLibrary() == -3); // missing working credential is not a Steam rejection
    if (api.shutdown) api.shutdown();
    assert(FreeLibrary(dll));
    // The signed-out background refresh did not create any account files.
    assert(DeleteFileW(legacy.c_str()) && DeleteFileW(scoped.c_str()));
    assert(RemoveDirectoryW(argv[2]));
    std::puts("Staged Steam DLL passed initialization, first-run sign-in screen and B-skip.");
}
#else
int main() {
    CheckConsoleRecovery();
    checkReinstallQr();
    checkLibraryMembership();
    checkSteamPackagesAndPlay();
    checkProviderSelection();
    checkGameTransfers();
    checkSavedLoginResults();
    checkGameLoginWait();
    checkBackgroundLibraryRefresh();
    std::puts("Steam source selection and saved-session result tests passed.");
}
#endif
