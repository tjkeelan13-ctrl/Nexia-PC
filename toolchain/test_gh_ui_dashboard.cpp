#include "../src/loader/gh_ui_dashboard.h"

#include <cassert>
#include <string_view>

using std::wstring_view;

#ifdef GH_NEXIA_CONSOLE_THEME
static_assert(wstring_view(GH_PRODUCT_HEADING) == L"NEXIA PC");
static_assert(wstring_view(GH_PRODUCT_NAME_W) == L"Nexia PC");
#else
static_assert(wstring_view(GH_PRODUCT_HEADING) == L"GREENHOUSE");
static_assert(wstring_view(GH_PRODUCT_NAME_W) == L"Greenhouse");
#endif

static_assert(wstring_view(GhDashboardLabelsFor(0, 0).title) == GH_PRODUCT_HEADING);
static_assert(wstring_view(GhDashboardLabelsFor(0, 0).breadcrumb) == L"Library  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(0, 1).breadcrumb) == L"Library  ›  Installed");
static_assert(wstring_view(GhDashboardLabelsFor(0, 2).breadcrumb) == L"Library  ›  Not installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, 0).title) == L"NEXIA PC");
static_assert(wstring_view(GhDashboardLabelsFor(1, 0).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(1, 1).breadcrumb) == L"Dashboard  ›  Installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, 2).breadcrumb) == L"Dashboard  ›  Not installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, -1).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(1, 3).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(2, 0).title) == GH_PRODUCT_HEADING);

int main()
{
    using enum GhDashboardAction;

    GhDashboardMenu basic(false);
    assert(basic.ConsoleCount() == 2);
    assert(basic.ConsoleAction(-1) == None && basic.ConsoleAction(2) == None);
    assert(basic.Apply(ghinput::Open) == Library);
    assert(basic.Apply(ghinput::Up) == None && basic.Focus() == Library);
    assert(basic.Apply(ghinput::Right) == None && basic.Focus() == Packages);
    assert(basic.Apply(ghinput::Open) == Packages);
    assert(basic.Apply(ghinput::Down) == None && basic.Focus() == Themes);
    assert(basic.Apply(ghinput::Down) == None && basic.Focus() == Themes);
    assert(basic.Apply(ghinput::Up | ghinput::Down) == None && basic.Focus() == Themes);
    assert(basic.Apply(ghinput::Open) == Themes);
    assert(basic.Apply(ghinput::Back | ghinput::Open) == Library);
    assert(basic.Apply(ghinput::Left) == None && basic.Focus() == Library);
    basic.SetRecent(true);
    assert(basic.Apply(ghinput::Up) == None && basic.Focus() == Recent);
    assert(basic.Apply(ghinput::Open) == Recent);
    assert(basic.Apply(ghinput::Down) == None && basic.Focus() == Library);
    assert(basic.Apply(ghinput::Up) == None && basic.Focus() == Recent);
    basic.SetRecent(false);
    assert(basic.Focus() == Library);

    GhDashboardMenu full(true);
    assert(full.ConsoleCount() == 3 && full.ConsoleAction(2) == Diagnostics);
    ghinput::MenuController controller;
    const ghinput::MenuBindings bindings;
    auto update = [&](ghinput::PadSample sample, uint32_t now) {
        return full.Apply(controller.Poll(sample, bindings, now));
    };
    assert(update({ghinput::A, 0, 0, true}, 0) == None);
    assert(update({0, 0, 0, true}, 1) == None);
    assert(update({ghinput::DpadRight, 0, 0, true}, 2) == None && full.Focus() == Packages);
    assert(update({ghinput::A, 0, 0, true}, 3) == Packages);
    controller.Reset(); // a subpage returned while its confirm button was held
    assert(update({ghinput::A, 0, 0, true}, 4) == None);
    assert(update({0, 0, -20000, true}, 5) == None && full.Focus() == Themes);
    assert(update({0, 0, 0, true}, 6) == None);
    assert(update({ghinput::DpadDown, 0, 0, true}, 7) == None && full.Focus() == Diagnostics);
    assert(update({ghinput::A, 0, 0, true}, 8) == Diagnostics);
    assert(update({0, 0, 0, false}, 9) == None);
    assert(update({ghinput::B, 0, 0, true}, 10) == None);
    assert(update({0, 0, 0, true}, 11) == None);
    assert(update({ghinput::B, 0, 0, true}, 12) == Library);

    assert(GhDashboardRecentEligible(true, false, false, true, 1));
    assert(!GhDashboardRecentEligible(true, false, false, true, 0));
    assert(!GhDashboardRecentEligible(false, false, false, true, 1));
    assert(!GhDashboardRecentEligible(true, true, false, true, 1));
    assert(!GhDashboardRecentEligible(true, false, true, true, 1));
    assert(!GhDashboardRecentEligible(true, false, false, false, 1));

    assert(GhDashboardLibraryStatus(0) == L"No games installed");
    assert(GhDashboardLibraryStatus(1) == L"1 game installed");
    assert(GhDashboardLibraryStatus(12) == L"12 games installed");
    assert(GhDashboardPackagesStatus(-2) == L"Checking for package updates");
    assert(GhDashboardPackagesStatus(-1) == L"Package update check unavailable");
    assert(GhDashboardPackagesStatus(0) == L"No package updates");
    assert(GhDashboardPackagesStatus(1) == L"1 update available");
    assert(GhDashboardPackagesStatus(2) == L"2 updates available");
}
