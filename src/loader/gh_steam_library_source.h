#pragma once
#include "gh_addon_abi.h"
#include "gh_console_signin_policy.h"
#include "gh_nexia_config.h"
#include <algorithm>
#include <cstring>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <vector>
#include <cwchar>
#include <string>

namespace ghsteamlib {

inline constexpr wchar_t kAddonDirectory[] = L"addons\\steam\\";

inline constexpr char kSteamPackage[] = "steam-runtime";

// Historic repository IDs and the MSIX provider are different sources of the
// same library capability. Only the canonical signed package installs a runtime.
inline bool IsSteamPackage(std::string_view type, std::string_view id)
{
    return type == "addon" && (id == kSteamPackage || id == "steam" || id == "steam-library");
}

// Keep the canonical record's versions and install actions. The account
// actions belong to the loaded library, which may be built into the MSIX.
template <typename Row>
int MergePackageRows(std::vector<Row>& rows, bool library, int signOutSlot)
{
    if (!library && std::none_of(rows.begin(), rows.end(),
        [](const Row& row) { return IsSteamPackage(row.type, row.id); })) return -1;
    rows.erase(std::remove_if(rows.begin(), rows.end(), [](const Row& row) {
        return IsSteamPackage(row.type, row.id) && row.id != kSteamPackage;
    }), rows.end());
    auto row = std::find_if(rows.begin(), rows.end(), [](const Row& r) {
        return r.type == "addon" && r.id == kSteamPackage;
    });
    if (row == rows.end()) {
        rows.emplace_back(); row = rows.end() - 1;
        row->type = "addon"; row->id = kSteamPackage;
    }
    row->name = "Steam"; row->steam = true; row->library = library; row->addon = signOutSlot;
    return static_cast<int>(row - rows.begin());
}

enum class RuntimeRoute { Play, OfferInstall, RequireInstall, Restart, LoginUnavailable };

inline RuntimeRoute CheckPlay(bool steamGame, bool required, bool verified, bool mappedDifferent,
                              bool loginFailed = false, bool setupFailed = false)
{
    if (!steamGame && !required) return RuntimeRoute::Play;
    // A setup failure has no verified path to compare against a resident DLL.
    // Retry provisioning before a restart, and prevent offline use of the stale module.
    if (mappedDifferent) return setupFailed ? RuntimeRoute::RequireInstall : RuntimeRoute::Restart;
    if (verified) return loginFailed ? RuntimeRoute::LoginUnavailable : RuntimeRoute::Play;
    return required ? RuntimeRoute::RequireInstall : RuntimeRoute::OfferInstall;
}

// A launch redirected by the Steam recovery path gets exactly one automatic
// restart across process boundaries. Pending installs and their metadata stay alive.
enum class RestartAction { WaitForDownloads, Automatic, Manual };
inline RestartAction RestartForPlay(bool tried, bool downloading) {
    return downloading ? RestartAction::WaitForDownloads : tried ? RestartAction::Manual : RestartAction::Automatic;
}

// The packaged bridge and GetModuleFileNameW can spell the same Windows path
// differently. Keep non-drive namespaces distinct.
inline std::wstring RuntimePathKey(std::wstring path) {
    std::replace(path.begin(), path.end(), L'/', L'\\');
    if (path.size() >= 7 && path.starts_with(L"\\\\?\\") && path[5] == L':' && path[6] == L'\\')
        path.erase(0, 4);
    while (path.size() > 3 && path.back() == L'\\') path.pop_back();
    return path;
}

inline bool CanPlayOffline(RuntimeRoute route, bool required)
{
    return route == RuntimeRoute::OfferInstall || (route == RuntimeRoute::LoginUnavailable && !required);
}

// The Steam provider enumerates its signed-in account's owned app IDs. An
// informational tile or another add-on's acquisition offer supplies no such evidence.
inline bool IsOwnedRow(const char* provider, bool signedIn, const GhAddonRow& row)
{
    return signedIn && provider && std::strcmp(provider, "steam") == 0 &&
           row.kind == GH_ROW_ACQUIRE && row.app != 0;
}

inline bool IsLibraryProvider(const GhAddonApi& api)
{
    return api.abi == GH_ADDON_ABI && GH_ADDON_HAS(&api, signIn) &&
           api.id && std::strcmp(api.id, "steam") == 0 && api.enumerate && api.acquire;
}

// The metadata lease is held only for a provider call. While offline the same
// worker sleeps, leaving gameplay sign-in and downloads free to use the lease.
struct LibraryRefresh {
    using Milliseconds = std::chrono::milliseconds;
    static constexpr Milliseconds FirstRetry{5000}, MaxRetry{300000};
    static constexpr Milliseconds NextDelay(Milliseconds last) {
        return (std::min)(last * 2, MaxRetry);
    }

    int slot = -1;
    unsigned generation = 0;
    std::atomic<bool> done{false}, waiting{false};
    int result = -1; // published by done

    void RetryNow() {
        std::lock_guard lock(control);
        if (waiting) {
            expedite = true;
            wake.notify_one();
        }
    }
    void Cancel() {
        std::lock_guard lock(control);
        cancelled = true;
        wake.notify_one();
    }

    template<class Refresh>
    void Run(std::timed_mutex& metadata, const std::atomic<unsigned>& current, Refresh refresh,
             Milliseconds delay = FirstRetry) noexcept
    {
        while (!cancelled && generation == current.load()) {
            try {
                const std::lock_guard lock(metadata);
                if (cancelled || generation != current.load()) break;
                result = refresh();
            } catch (...) { result = -1; }
            // The add-on reserves -1 for transient connection failures. A
            // rejected login (-2) or an account change (-3) ends this session.
            if (result != -1) break;
            std::unique_lock lock(control);
            if (cancelled || generation != current.load()) break;
            waiting = true;
            wake.wait_for(lock, delay, [&] { return expedite || cancelled.load(); });
            waiting = false;
            expedite = false;
            delay = NextDelay(delay);
        }
        done.store(true);
    }
private:
    std::mutex control;
    std::condition_variable wake;
    std::atomic<bool> cancelled{false};
    bool expedite = false;
};

inline bool CanRefreshLibrary(const GhAddonApi& api)
{
    return IsLibraryProvider(api) && GH_ADDON_HAS(&api, beginLibrarySession) && GH_ADDON_HAS(&api, refreshLibrary);
}

inline bool CanKeepRecovered(const GhAddonApi& api)
{
    wchar_t account[128]{};
    return GH_ADDON_HAS(&api, renewLibrarySession) && GH_ADDON_HAS(&api, account) && api.account(account, 128);
}

// A reinstalled app can still have an encrypted account backup. Give the
// player a new code first. Only B (no approval and no error label) selects
// the saved account. Recheck that it remains readable and has not been rejected.
inline int StartLibrary(const GhAddonApi& api, ghconsolelogin::SignInRoute route,
                        wchar_t* label, uint32_t cap, bool& keptRecovered)
{
    using ghconsolelogin::SignInRoute;
    keptRecovered = false;
    if (route == SignInRoute::ScanOrKeep && GH_ADDON_HAS(&api, renewLibrarySession)) {
        const int result = api.renewLibrarySession(label, cap);
        if (result) return result; // -1 also committed a replacement
        if (!label || !cap || label[0] || !CanKeepRecovered(api)) return 0;
        keptRecovered = true;
    }
    return api.beginLibrarySession(label, cap, route != SignInRoute::OpenLocal && !keptRecovered);
}

inline bool ShouldLoadBundled(const GhAddonApi* installedSteam)
{
    return !installedSteam || !IsLibraryProvider(*installedSteam);
}

inline bool FastDownloadsEnabled(bool integrationProfile, bool missing, std::string_view saved)
{
    return missing ? integrationProfile : ghnexia::OptedIn(saved);
}

// Existing authenticated installations retain their own account, engine, Workshop and library.
// Use the packaged transfer path only for upstream providers using the same saved account.
inline const GhAddonApi& GameTransfer(const GhAddonApi& source, std::string_view package,
                                      bool fast, const GhAddonApi* (*loadPackaged)())
{
    if (!fast || (package != "steam-runtime" && package != "steam") || !IsLibraryProvider(source) ||
        !source.service || std::strcmp(source.service, "steam-runtime") != 0 ||
        (GH_ADDON_HAS(&source, parallelGameDownloads) && GH_ADDON_HAS(&source, reportsDownloadIo)) ||
        !GH_ADDON_HAS(&source, account))
        return source;
    const GhAddonApi* transfer = loadPackaged();
    if (!transfer || !GH_ADDON_HAS(transfer, parallelGameDownloads) || !GH_ADDON_HAS(transfer, reportsDownloadIo) ||
        !GH_ADDON_HAS(transfer, acquireCancels) || !GH_ADDON_HAS(transfer, account))
        return source;
    wchar_t signedIn[128]{}, saved[128]{};
    const uint32_t size = source.account(signedIn, 128);
    if (!size || size >= 128 || transfer->account(saved, 128) != size ||
        std::wmemcmp(signedIn, saved, size) != 0) return source;
    return *transfer;
}

inline bool ConfigureBundledApi(GhAddonApi& api)
{
    if (!IsLibraryProvider(api) || !GH_ADDON_HAS(&api, account) || !GH_ADDON_HAS(&api, signOut))
        return false;
    // This DLL provides the owned library. The separate repository package owns the game runtime.
    api.service = nullptr;
    return true;
}

} // namespace ghsteamlib
