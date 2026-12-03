#pragma once
#include "gh_addon_abi.h"
#include "gh_nexia_config.h"
#include <cstring>
#include <cwchar>

namespace ghsteamlib {

inline constexpr wchar_t kAddonDirectory[] = L"addons\\steam\\";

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
