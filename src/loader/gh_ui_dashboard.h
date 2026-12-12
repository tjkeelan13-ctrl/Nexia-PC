// Dashboard navigation and labels shared by the native launcher and host tests.
#pragma once

#include "gh_product_name.h"
#include "gh_universal_input.h"

#include <algorithm>
#include <string>

enum class GhDashboardAction { None, Library, Recent, Updates, Settings, Installed, Available, Search, Manage, Diagnostics, Store, Tools, QuickPlay, Favorite };

class GhDashboardMenu {
public:
    explicit GhDashboardMenu(bool) {}

    void SetRecent(bool available)
    {
        hasRecent_ = available;
        if (!hasRecent_ && left_ == GhDashboardAction::Recent)
            left_ = GhDashboardAction::Library;
    }

    int ConsoleCount() const { return 2; }

    GhDashboardAction ConsoleAction(int index) const
    {
        if (index < 0 || index >= ConsoleCount()) return GhDashboardAction::None;
        constexpr GhDashboardAction rows[] = {
            GhDashboardAction::Updates, GhDashboardAction::Settings,
        };
        return rows[index];
    }

    GhDashboardAction Focus() const { return onConsole_ ? ConsoleAction(consoleRow_) : left_; }

    GhDashboardAction Apply(uint8_t actions)
    {
        if (actions & ghinput::Back) return GhDashboardAction::None;
        if (actions & ghinput::Open) return Focus();
        if (bool(actions & ghinput::Right) != bool(actions & ghinput::Left)) {
            onConsole_ = (actions & ghinput::Right) != 0;
            return GhDashboardAction::None;
        }
        const int step = bool(actions & ghinput::Down) - bool(actions & ghinput::Up);
        if (onConsole_) {
            consoleRow_ = std::clamp(consoleRow_ + step, 0, ConsoleCount() - 1);
        } else if (step < 0 && hasRecent_) {
            left_ = GhDashboardAction::Recent;
        } else if (step > 0) {
            left_ = GhDashboardAction::Library;
        }
        return GhDashboardAction::None;
    }

private:
    bool hasRecent_ = false;
    bool onConsole_ = false;
    int consoleRow_ = 0;
    GhDashboardAction left_ = GhDashboardAction::Library;
};

inline std::wstring GhDashboardLibraryStatus(int installed)
{
    if (installed <= 0) return L"No games installed";
    return std::to_wstring(installed) + (installed == 1 ? L" game installed" : L" games installed");
}

constexpr bool GhCanInstallPackage(bool offered, bool installed, uint64_t availableVersion, uint64_t currentVersion)
{
    return offered && (!installed || availableVersion > currentVersion);
}

inline std::wstring GhDashboardPackagesStatus(int updates)
{
    if (updates == -2) return L"Checking…";
    if (updates < 0) return L"Check unavailable";
    if (updates == 0) return L"No updates";
    return std::to_wstring(updates) + (updates == 1 ? L" update available" : L" updates available");
}

inline bool GhDashboardRecentEligible(bool launch, bool incomplete, bool blocked,
                                       bool resolvedGuest, uint32_t lastPlayed)
{
    return launch && !incomplete && !blocked && resolvedGuest && lastPlayed != 0;
}

struct GhDashboardLabels {
    const wchar_t* title;
    const wchar_t* breadcrumb;
};

inline constexpr GhDashboardLabels GhDashboardLabelsFor(unsigned variant, int drawer)
{
    constexpr const wchar_t* library[] = {
        L"Library  ›  All titles", L"Library  ›  Installed", L"Library  ›  Not installed",
    };
    constexpr const wchar_t* dashboard[] = {
        L"Dashboard  ›  All titles", L"Dashboard  ›  Installed", L"Dashboard  ›  Not installed",
    };
    const int section = drawer >= 0 && drawer < 3 ? drawer : 0;
    return variant == 1 ? GhDashboardLabels{L"NEXIA PC", dashboard[section]}
                        : GhDashboardLabels{GH_PRODUCT_HEADING, library[section]};
}
