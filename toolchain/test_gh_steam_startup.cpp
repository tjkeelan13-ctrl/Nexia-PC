#include "gh_steam_library_source.h"
#include "cm_saved_login.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>

#if defined(NDEBUG)
#error Run this regression with assertions enabled.
#endif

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

static void checkSavedLoginResults() {
    for (int transient : {0, 2, 3, 10, 84}) assert(!ghdl::saved_login_needs_qr(transient));
    for (int rejected : {5, 26, 27}) assert(ghdl::saved_login_needs_qr(rejected));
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
    checkProviderSelection();
    checkGameTransfers();
    checkSavedLoginResults();
    assert(argc == 3);
    // Never read an existing user's desktop or console data.
    assert(CreateDirectoryW(argv[2], nullptr));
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
    assert(ghsteamlib::ConfigureBundledApi(api));
    wchar_t label[128]{};
    assert(api.account(label, 128) == 0);
    assert(api.signIn(label, 128) == 0);
    assert(frames == 1 && std::wcsstr(label, L"skipped"));
    int rows = 0;
    api.enumerate(&rows, [](void* n, const GhAddonRow*) { ++*static_cast<int*>(n); });
    assert(rows == 0);
    if (api.shutdown) api.shutdown();
    assert(FreeLibrary(dll));
    // B-skip must leave the empty state directory free of new files.
    assert(RemoveDirectoryW(argv[2]));
    std::puts("Staged Steam DLL passed initialization, first-run sign-in screen and B-skip.");
}
#else
int main() {
    checkProviderSelection();
    checkGameTransfers();
    checkSavedLoginResults();
    std::puts("Steam source selection and saved-session result tests passed.");
}
#endif
