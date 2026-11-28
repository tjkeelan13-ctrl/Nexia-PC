#include "../src/loader/gh_ui_dashboard.h"

#include <string_view>

using std::wstring_view;

static_assert(wstring_view(GhDashboardLabelsFor(0, 0).title) == L"GREENHOUSE");
static_assert(wstring_view(GhDashboardLabelsFor(0, 0).breadcrumb) == L"Library  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(0, 1).breadcrumb) == L"Library  ›  Installed");
static_assert(wstring_view(GhDashboardLabelsFor(0, 2).breadcrumb) == L"Library  ›  Not installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, 0).title) == L"NEXIA PC");
static_assert(wstring_view(GhDashboardLabelsFor(1, 0).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(1, 1).breadcrumb) == L"Dashboard  ›  Installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, 2).breadcrumb) == L"Dashboard  ›  Not installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, -1).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(1, 3).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(2, 0).title) == L"GREENHOUSE");

int main() {}
