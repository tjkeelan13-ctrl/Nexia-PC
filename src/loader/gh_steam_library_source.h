#pragma once
#include "gh_addon_abi.h"
#include <cstring>

namespace ghsteamlib {

inline constexpr wchar_t kAddonDirectory[] = L"addons\\steam\\";

inline bool IsLibraryProvider(const GhAddonApi& api)
{
    return api.abi == GH_ADDON_ABI && GH_ADDON_HAS(&api, signIn) &&
           api.id && std::strcmp(api.id, "steam") == 0 && api.enumerate && api.acquire;
}

inline bool ShouldLoadBundled(const GhAddonApi* installedSteam)
{
    return !installedSteam || !IsLibraryProvider(*installedSteam);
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
