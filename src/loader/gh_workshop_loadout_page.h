// Local-only Workshop management, also reachable from a Home pin when offline.
#pragma once

static bool LuiStoreLoadouts(uint32_t app, const ghws::Loadouts& sets)
{
    return app && ghrepo::WriteFileAtomic(ghws::LoadoutPath(kLocalState,app),ghws::EncodeLoadouts(sets));
}

static bool LuiSaveWorkshopPolicy(uint32_t app, const ghws::Policy& policy)
{
    ghws::Loadouts sets;
    if (!ghws::ReadLoadouts(kLocalState,app,sets)) return false;
    if (sets.active.empty())
        return !policy.only && policy.disabled.size() <= ghws::MaxItems &&
            ghrepo::WriteFileAtomic(LuiWorkshopPolicyPath(app),ghws::Serialize(policy));
    if (!policy.only || policy.only->size() > ghws::MaxItems) return false;
    if (sets.active == ghws::Vanilla) {
        if (policy.paused || !policy.only->empty()) return false;
        sets.active.clear();
    } else {
        const int i = sets.Find(sets.active);
        if (i < 0) return false;
        sets.sets[i].ids = *policy.only;
        sets.sets[i].paused = policy.paused;
    }
    return LuiStoreLoadouts(app,sets);
}

static bool LuiSnapshotWorkshop(uint32_t app, std::set<uint64_t>& items)
{
    ghws::Policy policy;
    if (!LuiReadWorkshopPolicy(app,policy)) return false;
    if (policy.paused) { items.clear(); return true; }
    if (policy.only) { items = *policy.only; return true; }
    const auto path = std::wstring(kLocalState) + L"gh_workshop_" + std::to_wstring(app) + L".txt";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
        items.clear(); return true;
    }
    std::vector<uint8_t> data;
    if (!ghrepo::ReadFileAll(path,data,16u<<20)) return false;
    if (data.empty()) { items.clear(); return true; }
    return ghws::SnapshotInstalled({reinterpret_cast<const char*>(data.data()),data.size()},policy,items);
}

static void LuiWorkshopLoadoutPicker(uint32_t app, const std::set<uint64_t>& marked)
{
    if (!app || !LuiInit()) return;
    ghws::Loadouts sets;
    const bool readable = ghws::ReadLoadouts(kLocalState,app,sets);
    std::wstring heading = L"Workshop loadouts";
    if (const auto* title = LuiSteamInstallTitle(app); title && !title->name.empty())
        heading += L"  ·  " + ghrepo::Widen(title->name);
    std::wstring status = readable ? L"" : L"Could not read saved loadouts";
    ghinput::MenuController nav;
    int sel = 0;
    enum { Standard, Vanilla, New, FirstSet };
    if (sets.active == ghws::Vanilla) sel = Vanilla;
    else if (!sets.active.empty()) sel = FirstSet + sets.Find(sets.active);
    std::set<uint64_t> draft;
    bool naming = false, confirmDelete = false;
    const auto previousQuery = g_pickQuery;
    auto persist = [&](ghws::Loadouts next, const wchar_t* message) {
        if (!LuiStoreLoadouts(app,next)) { status = L"Could not save loadouts"; return false; }
        sets = std::move(next); status = message; return true;
    };
    auto finishNaming = [&] {
        PickerOskHide();
        naming = false;
        g_pickQuery = previousQuery;
        g_pickSelStart = g_pickSelEnd = static_cast<int>(g_pickQuery.size());
    };
    for (;;) {
        const WORD pressed = LuiMenuPressed(nav);
        if (naming) {
            bool changed = false;
            {
                std::lock_guard lock(g_pickKbMu);
                if (g_pickOskOpen && g_pickQueryChanged) { g_pickKbBack = 0; g_pickKbChars.clear(); }
                g_pickQueryChanged = false;
                if (g_pickKbClear) { g_pickQuery.clear(); g_pickKbClear = false; changed = true; }
                for (; g_pickKbBack > 0; --g_pickKbBack) {
                    if (!g_pickQuery.empty()) { g_pickQuery.pop_back(); changed = true; }
                }
                if (!g_pickKbChars.empty()) { g_pickQuery += g_pickKbChars; g_pickKbChars.clear(); changed = true; }
            }
            if (changed && g_pickOskOpen) {
                g_pickSelStart = g_pickSelEnd = static_cast<int>(g_pickQuery.size()); PickerOskNotifyText();
            }
            if (pressed & XINPUT_GAMEPAD_B) finishNaming();
            else if ((pressed & XINPUT_GAMEPAD_START) || !g_pickOskOpen) {
                const auto name = ghrepo::Narrow(g_pickQuery);
                finishNaming();
                auto next = sets;
                if (!next.Create(name,draft)) status = L"Use a unique name, 1–32 letters, numbers, spaces, - or _";
                else if (persist(std::move(next),L"Loadout saved. Select it to use on launch."))
                    sel = FirstSet + sets.Find(name);
            }
        } else if (confirmDelete) {
            if (pressed & XINPUT_GAMEPAD_B) confirmDelete = false;
            else if (pressed & XINPUT_GAMEPAD_A) {
                const int i = sel - FirstSet;
                auto next = sets;
                if (ghws::SameName(next.active,next.sets[i].name)) next.active.clear();
                next.sets.erase(next.sets.begin()+i);
                if (persist(std::move(next),L"Loadout removed")) sel = Standard;
                confirmDelete = false;
            }
        } else {
            if (pressed & XINPUT_GAMEPAD_B) return;
            if ((pressed & XINPUT_GAMEPAD_DPAD_UP) && sel > 0) --sel;
            if ((pressed & XINPUT_GAMEPAD_DPAD_DOWN) && sel+1 < FirstSet+static_cast<int>(sets.sets.size())) ++sel;
            if (readable && sel >= FirstSet && (pressed & XINPUT_GAMEPAD_X)) confirmDelete = true;
            else if (readable && (pressed & XINPUT_GAMEPAD_A)) {
                if (sel == New) {
                    if (sets.sets.size() >= ghws::MaxLoadouts) status = L"Remove a loadout to save another";
                    else if (marked.empty() && !LuiSnapshotWorkshop(app,draft)) status = L"Could not read installed Workshop items";
                    else {
                        if (!marked.empty()) draft = marked;
                        g_pickQuery.clear(); g_pickQueryChanged = false;
                        { std::lock_guard lock(g_pickKbMu); g_pickKbChars.clear(); g_pickKbBack = 0; g_pickKbClear = false; }
                        naming = true; PickerOskShow();
                    }
                } else {
                    auto next = sets;
                    if (sel == Standard) next.active.clear();
                    else if (sel == Vanilla) next.active = ghws::Vanilla;
                    else next.active = sets.sets[sel-FirstSet].name;
                    persist(std::move(next),L"Selected for the next launch");
                }
            }
        }

        GhUiListVM vm;
        vm.chrome.title.setElided(heading.c_str());
        vm.chrome.status.setElided(status.c_str());
        vm.chrome.addHint(GH_GLYPH_B,L"Back");
        if (confirmDelete || naming) {
            if (confirmDelete) {
                vm.chrome.subline.setElided((L"Remove "+ghrepo::Widen(sets.sets[sel-FirstSet].name)+L" from this console?").c_str());
                vm.chrome.addHint(GH_GLYPH_A,L"Remove");
            } else {
                vm.chrome.subline.setElided((L"Name this loadout  ·  "+std::to_wstring(draft.size())+L" items").c_str());
                vm.chrome.search = vm.chrome.searchActive = true;
                vm.chrome.searchLine.setElided(g_pickQuery.c_str());
                vm.chrome.addHint(GH_GLYPH_START,L"Save");
            }
        } else {
            vm.chrome.subline.set(L"Choose which Workshop items load on this console");
            vm.chrome.addHint(GH_GLYPH_A,L"Select");
            if (sel >= FirstSet) vm.chrome.addHint(GH_GLYPH_X,L"Remove");
            vm.count = FirstSet + static_cast<int>(sets.sets.size()); vm.sel = sel;
        }
        struct View { const ghws::Loadouts& sets; size_t marked; } view{sets,marked.size()};
        vm.ctx = &view;
        vm.fill = [](void* ctx,int i,GhUiRow& row) {
            const auto& v = *static_cast<View*>(ctx);
            bool active = false;
            if (i == Standard) {
                row.title.set(L"Standard"); row.sub.set(L"Use your usual Workshop enable and disable choices");
                active = v.sets.active.empty();
            } else if (i == Vanilla) {
                row.title.set(L"Vanilla"); row.sub.set(L"Launch without Workshop items"); active = v.sets.active == ghws::Vanilla;
            } else if (i == New) {
                row.title.set(v.marked ? L"Save marked items as a loadout" : L"Save current items as a loadout");
                row.sub.setElided(v.marked ? (std::to_wstring(v.marked)+L" marked items").c_str() : L"Save the current set or enabled items from your local Workshop inventory");
            } else {
                const auto& entry = v.sets.sets[i-FirstSet];
                row.title.setElided(ghrepo::Widen(entry.name).c_str());
                row.sub.setElided((std::to_wstring(entry.ids.size())+(entry.paused ? L" items  ·  paused" : L" items")).c_str());
                active = ghws::SameName(v.sets.active,entry.name);
            }
            if (active) row.right.set(L"Selected");
        };
        g_lui.dc->BeginDraw(); GhUiPageList(vm); g_lui.dc->EndDraw();
        LuiPresent(); Sleep(16);
    }
}
static void LuiWorkshopLoadouts(uint32_t app)
{
    LuiWorkshopLoadoutPicker(app,{});
}
