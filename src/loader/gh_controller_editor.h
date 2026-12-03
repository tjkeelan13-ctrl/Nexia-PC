// Settings > Controls. All edits stay in memory until the player chooses Save.
#pragma once

struct LuiBindingRow {
    std::wstring label;
    std::wstring value;
};

static int LuiBindingChoice(const std::wstring& title, const std::wstring& status,
                            const std::vector<LuiBindingRow>& rows, int initial = 0)
{
    GhUiListVM vm;
    vm.chrome.title.setElided(title.c_str());
    vm.chrome.status.setElided(status.c_str());
    vm.chrome.footer.set(L"A  Select     B  Back");
    vm.emptyText.set(L"No configurable games");
    vm.emptySub.set(L"Install or add a game to configure its controller.");
    vm.count = int(rows.size());
    vm.sel = rows.empty() ? -1 : std::clamp(initial, 0, vm.count-1);
    vm.ctx = const_cast<std::vector<LuiBindingRow>*>(&rows);
    vm.fill = [](void* ctx, int i, GhUiRow& row) {
        const auto& item = (*static_cast<const std::vector<LuiBindingRow>*>(ctx))[i];
        row.title.setElided(item.label.c_str());
        row.right.setElided(item.value.c_str());
    };
    ghinput::MenuController nav;
    WORD previous = 0xffff;
    for (;;) {
        LuiPadPressed(previous);
        ghinput::PadSample sample;
        {
            std::lock_guard<std::mutex> lock(g_padMutex);
            sample = {g_padState.wButtons,g_padState.sThumbLX,g_padState.sThumbLY,g_padConnected || g_synSticky};
        }
        const auto actions = nav.Poll(sample, {}, GetTickCount());
        if (actions & ghinput::Back) return -1;
        if (!rows.empty()) {
            if ((actions & ghinput::Up) && vm.sel > 0) --vm.sel;
            if ((actions & ghinput::Down) && vm.sel+1 < vm.count) ++vm.sel;
            if (actions & ghinput::Open) return vm.sel;
        }
        g_lui.dc->BeginDraw();
        GhUiPageList(vm);
        g_lui.dc->EndDraw();
        LuiPresent();
        Sleep(16);
    }
}

static std::wstring LuiBindingName(GhBind action)
{
    if (action.kind == GH_TGT_NONE) return L"Unbound";
    wchar_t name[40]{};
    GhTgtLabel(action, name, 40);
    return name;
}

static bool LuiPickBinding(int src, bool combination, GhBind& action)
{
    std::vector<GhBind> targets{{}};
    if (GhSrcIsAnalog(src)) {
        for (int kind : {GH_TGT_MOUSE, GH_TGT_WASD, GH_TGT_ARROWS}) targets.push_back({kind,0});
    } else {
        for (int kind : {GH_TGT_WHEEL_UP, GH_TGT_WHEEL_DOWN, GH_TGT_MOUSE_LEFT,
                         GH_TGT_MOUSE_RIGHT, GH_TGT_MOUSE_MIDDLE}) targets.push_back({kind,0});
        for (int key : {VK_RETURN,VK_ESCAPE,VK_SPACE,VK_TAB,VK_SHIFT,VK_CONTROL,VK_MENU,
                        VK_UP,VK_DOWN,VK_LEFT,VK_RIGHT,VK_BACK,VK_DELETE,VK_HOME,VK_END,
                        VK_PRIOR,VK_NEXT,VK_INSERT,VK_CAPITAL,VK_OEM_3,VK_OEM_MINUS,
                        VK_OEM_PLUS,VK_OEM_4,VK_OEM_6,VK_OEM_1,VK_OEM_7,VK_OEM_COMMA,
                        VK_OEM_PERIOD,VK_OEM_2}) targets.push_back({GH_TGT_KEY,key});
        for (int key='A'; key<='Z'; ++key) targets.push_back({GH_TGT_KEY,key});
        for (int key='0'; key<='9'; ++key) targets.push_back({GH_TGT_KEY,key});
        for (int key=VK_F1; key<=VK_F12; ++key) targets.push_back({GH_TGT_KEY,key});
    }
    std::vector<LuiBindingRow> rows;
    int selection = 0;
    for (const auto& target : targets) {
        if (target.kind==action.kind && target.vk==action.vk) selection = int(rows.size());
        rows.push_back({LuiBindingName(target),L""});
    }
    const int picked = LuiBindingChoice(GhSrcLabel(src),
        combination ? L"Choose the action for this combination." : L"Choose an action for this control.",rows,selection);
    if (picked < 0) return false;
    action = targets[picked];
    return true;
}

static bool LuiEditButtons(GhInputProfile& profile, bool combinations)
{
    int selected = 0;
    bool changed = false;
    for (;;) {
        std::vector<LuiBindingRow> rows;
        for (int i=0;i<(combinations ? GH_SRC_LS : GH_SRC_COUNT);++i) {
            std::wstring value = LuiBindingName(profile.bind[i]);
            if (combinations) {
                const auto mod = profile.modifiers[i];
                value = mod ? std::wstring(GhSrcLabel(mod-1)) + L" + " + GhSrcLabel(i) +
                              L" → " + LuiBindingName(profile.combo[i]) : L"Add combination";
            }
            rows.push_back({GhSrcLabel(i),value});
        }
        selected = LuiBindingChoice(combinations ? L"Button combinations" : L"Buttons and sticks",
            combinations ? L"Choose the button to press while holding a modifier." : L"Unbound controls pass through to the game.",rows,selected);
        if (selected < 0) return changed;
        if (!combinations) {
            changed |= LuiPickBinding(selected,false,profile.bind[selected]);
            continue;
        }
        std::vector<LuiBindingRow> mods{{L"Clear combination",L""}};
        std::vector<int> sources{-1};
        int current = 0;
        for (int i=0;i<GH_SRC_LS;++i) {
            if (!ghcontrols::ValidPair(selected,i)) continue;
            if (profile.modifiers[selected]==i+1) current = int(mods.size());
            mods.push_back({GhSrcLabel(i),L""});
            sources.push_back(i);
        }
        const int picked = LuiBindingChoice(L"Hold this modifier",L"Tap the modifier alone to use its mapped action.",mods,current);
        if (picked < 0) continue;
        GhBind action = profile.combo[selected];
        if (picked && !LuiPickBinding(selected,true,action)) continue;
        if (!picked || action.kind==GH_TGT_NONE) {
            profile.modifiers[selected] = 0;
            profile.combo[selected] = {};
        } else {
            profile.modifiers[selected] = uint8_t(sources[picked]+1);
            profile.combo[selected] = action;
        }
        changed = true;
    }
}

static bool LuiTuneController(GhInputProfile& profile)
{
    bool changed = false;
    int chosen = 0;
    for (;;) {
        const int percent = (profile.dead*100+16383)/32767;
        chosen = LuiBindingChoice(L"Stick and menu settings",L"Use the right stick for precision pointer control.",{
            {L"Pointer sensitivity",std::to_wstring(profile.sens)+L"%"},
            {L"Stick deadzone",std::to_wstring(percent)+L"%"},
            {L"Invert vertical pointer",profile.invertY ? L"On" : L"Off"},
            {L"D-pad menu focus",profile.menuNavigation ? L"On" : L"Off"},
            {L"Precision menu pointer",profile.precisionPointer ? L"On" : L"Off"}},chosen);
        if (chosen<0) return changed;
        if (chosen==2) profile.invertY = !profile.invertY;
        else if (chosen==3) profile.menuNavigation = !profile.menuNavigation;
        else if (chosen==4) profile.precisionPointer = !profile.precisionPointer;
        else {
            const int step = chosen==0 ? 5 : 2, start = chosen==0 ? 25 : 0, end = chosen==0 ? 200 : 90;
            std::vector<LuiBindingRow> values;
            for (int i=start;i<=end;i+=step) values.push_back({std::to_wstring(i)+L"%",L""});
            const int i = LuiBindingChoice(chosen==0 ? L"Pointer sensitivity" : L"Stick deadzone",
                chosen==0 ? L"100% is the default speed." : L"Lower values respond to smaller movements.",values,
                ((chosen==0 ? profile.sens : percent)-start+step/2)/step);
            if (i<0) continue;
            if (chosen==0) profile.sens = start+i*step;
            else profile.dead = (start+i*step)*32767/100;
        }
        changed = true;
    }
}

static void LuiEditPlayerBindings(const LauncherItem& game, GhInputScope scope, const std::wstring& dir)
{
    const auto slash = game.guest.find_last_of(L"/\\");
    const auto base = game.guest.substr(slash==std::wstring::npos ? 0 : slash+1);
    const auto* title = GhTitleByExe(base,game.app);
    if (!title && game.app) {
        for (const auto& candidate : GhTitles())
            if (candidate.steamAppId==game.app) { title=&candidate; break; }
    }
    GhInputProfile draft{};
    char saved[32]{};
    int enabled = 1;
    if (!(scope.Load(saved,enabled) ||
          (scope.player==1 && GhInputReadActive(game.app ? game.app : GhInputHashDir(dir.c_str()),saved,32,&enabled))) ||
        !GhInputLoadFile(saved,draft)) {
        if (!title || !GhInputLoadFile(title->input.c_str(),draft)) GhInputMakeOff(draft);
        enabled = strcmp(draft.id,"builtin-off")!=0;
    }
    const std::wstring heading = game.display + L" · Player " + std::to_wstring(scope.player);
    bool customized = false;
    int choice = 0;
    std::wstring message = L"Use a separate layout for each game and player.";
    for (;;) {
        choice = LuiBindingChoice(heading,message,{
            {L"Preset",draft.name},{L"Buttons and sticks",L""},{L"Button combinations",L""},
            {L"Stick and menu settings",L""},{L"Save and use for this game",L""},
            {L"Save without switching players",L""}},choice);
        if (choice<0) return;
        if (choice==0) {
            const char* presets[] = {"builtin-off","builtin-source","builtin-equipment","builtin-wasd","builtin-mouse"};
            const int p = LuiBindingChoice(L"Controller preset",L"Start from a preset, then customize its controls.",{
                {L"Native game controls",L""},{L"Classic FPS + menus",L""},{L"Native + bumper wheel",L""},
                {L"WASD + mouse",L""},{L"Pointer",L""}});
            if (p>=0) {
                GhInputBuiltinById(presets[p],draft);
                customized = false;
                enabled = p!=0;
            }
        } else if (choice<=3) {
            const bool edited = choice==3 ? LuiTuneController(draft) : LuiEditButtons(draft,choice==2);
            if (edited) { customized = true; enabled = 1; }
        } else {
            if (customized) {
                strcpy(draft.id,scope.ProfileId().c_str());
                swprintf(draft.name,32,L"Player %d layout",scope.player);
            }
            if (GhInputSaveProfile(draft) && scope.Store(draft.id,enabled!=0) &&
                (choice==5 || scope.Activate())) {
                message = choice==4 ? L"Saved. This layout will be used at the next launch." : L"Player layout saved.";
                customized = false;
            } else message = L"Could not save this layout. Check local storage and try again.";
        }
    }
}

static void LuiOpenControllerBindings(const std::vector<LauncherItem>& games)
{
    std::vector<LuiBindingRow> rows;
    std::vector<const LauncherItem*> titles;
    for (const auto& game : games) {
        if (game.kind==LauncherItem::kPlaceholder || game.display.empty() ||
            (!game.app && game.guest.empty())) continue;
        if (game.app && std::any_of(titles.begin(),titles.end(),[&](const auto* item){return item->app==game.app;})) continue;
        rows.push_back({game.display,L""});
        titles.push_back(&game);
    }
    int sel = 0;
    for (;;) {
        sel = LuiBindingChoice(L"Controller bindings",L"Choose a game.",rows,sel);
        if (sel<0) return;
        const auto& game = *titles[sel];
        const auto slash = game.guest.find_last_of(L"/\\");
        const auto dir = game.guest.substr(0,slash==std::wstring::npos ? 0 : slash+1);
        GhInputScope scope{game.app ? game.app : ghcontrols::LocalKey(game.guest),game.app!=0,1};
        for (;;) {
            const int current = scope.Selected();
            const int player = LuiBindingChoice(game.display,L"Choose a personal layout for the local game controller.",{
                {L"Player 1",current==1 ? L"Active" : L""},{L"Player 2",current==2 ? L"Active" : L""}},current-1);
            if (player<0) break;
            scope.player = player+1;
            LuiEditPlayerBindings(game,scope,dir);
        }
    }
}
