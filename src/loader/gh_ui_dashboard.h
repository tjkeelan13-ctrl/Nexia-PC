// Dashboard labels shared by the native launcher and the host preview.
#pragma once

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
