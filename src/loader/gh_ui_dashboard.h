// Dashboard navigation and labels shared by the native launcher and host tests.
#pragma once

#include "gh_universal_input.h"

#include <algorithm>
#include <string>

enum class GhDashboardAction { None, Library, Packages, Diagnostics };

class GhDashboardMenu {
public:
    explicit GhDashboardMenu(bool diagnostics) : diagnostics_(diagnostics) {}

    int Count() const { return diagnostics_ ? 3 : 2; }
    int Selection() const { return selection_; }

    GhDashboardAction Row(int index) const
    {
        if (index < 0 || index >= Count()) return GhDashboardAction::None;
        constexpr GhDashboardAction rows[] = {
            GhDashboardAction::Library, GhDashboardAction::Packages, GhDashboardAction::Diagnostics,
        };
        return rows[index];
    }

    GhDashboardAction Apply(uint8_t actions)
    {
        if (actions & ghinput::Back) return GhDashboardAction::Library;
        if (actions & ghinput::Open) return Row(selection_);
        const int step = bool(actions & ghinput::Down) - bool(actions & ghinput::Up);
        selection_ = std::clamp(selection_ + step, 0, Count() - 1);
        return GhDashboardAction::None;
    }

private:
    bool diagnostics_;
    int selection_ = 0;
};

inline std::wstring GhDashboardLibraryStatus(int installed)
{
    if (installed <= 0) return L"No games installed";
    return std::to_wstring(installed) + (installed == 1 ? L" game installed" : L" games installed");
}

inline std::wstring GhDashboardPackagesStatus(int updates)
{
    if (updates == -2) return L"Checking for package updates";
    if (updates < 0) return L"Package update check unavailable";
    if (updates == 0) return L"No package updates";
    return std::to_wstring(updates) + (updates == 1 ? L" update available" : L" updates available");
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
                        : GhDashboardLabels{L"GREENHOUSE", library[section]};
}
