// Native dashboard presentation, shared with the off-console renderer.
#pragma once

#include "gh_ui_dashboard.h"
#include "gh_ui_vm.h"

struct GhDashboardPageContext {
    const GhDashboardMenu& menu;
    int installed;
    int updates;
};

inline void GhDashboardFillRow(void* context, int row, GhUiRow& out)
{
    const auto& data = *static_cast<const GhDashboardPageContext*>(context);
    switch (data.menu.Row(row)) {
        case GhDashboardAction::Library:
            out.title.set(L"Library");
            out.sub.set(GhDashboardLibraryStatus(data.installed).c_str());
            break;
        case GhDashboardAction::Packages:
            out.title.set(L"Packages");
            out.sub.set(GhDashboardPackagesStatus(data.updates).c_str());
            break;
        case GhDashboardAction::Diagnostics:
            out.title.set(L"Export All Diagnostics");
            out.sub.set(L"Save categorized counts as a local ZIP");
            break;
        case GhDashboardAction::None:
            break;
    }
}

inline GhUiListVM GhDashboardPageVM(GhDashboardPageContext& data)
{
    GhUiListVM vm;
    vm.chrome.title.set(GhDashboardLabelsFor(1, 0).title);
    vm.chrome.addHint(GH_GLYPH_UPDOWN, L"Move");
    vm.chrome.addHint(GH_GLYPH_A, L"Open");
    vm.chrome.addHint(GH_GLYPH_B, L"Library");
    vm.count = data.menu.Count();
    vm.sel = data.menu.Selection();
    vm.ctx = &data;
    vm.fill = &GhDashboardFillRow;
    return vm;
}
