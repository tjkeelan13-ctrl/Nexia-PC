// Settings > Controls. All edits stay in memory until the player chooses Save.
#pragma once
#include <unordered_set>
#include "gh_binding_preview.h"
#include "gh_ui_page_bindings.h"

struct LuiBindingRow {
    std::wstring label;
    std::wstring value;
    const LauncherItem* game = nullptr; // present only on the game picker
    uint32_t art = 0;
};

static bool LuiBindingMediaAvailable(const LauncherItem& item)
{
    if (!item.app || !std::strcmp(item.source, "custom")) return false;
    std::lock_guard lock(ghart::g_art.mu);
    return ghart::Readable(item.app);
}

struct LuiBindingContext {
    const unsigned session = g_luiSteamAccountGeneration;
    const LauncherItem* game = nullptr; // pinned while editing a game or one of its players
    const LauncherItem* shown = nullptr;
    ghbinding::PreviewSource source;
    GhUiText name;
    GhUiStr<384> description;
#ifdef GH_PACKAGED_STEAM_LIBRARY
    std::shared_ptr<const ghstore::Page> snapshot;
#endif

    GhBindingGame Preview(const LauncherItem& item)
    {
        const uint64_t now = GetTickCount64();
        if (shown != &item || source.account != g_luiSteamAccountGeneration) {
            shown = &item;
            name.setElided(item.display.c_str());
            const bool owned = LuiBindingMediaAvailable(item);
            if (source.Select(item.app,!strcmp(item.source,"custom"),owned,g_luiSteamAccountGeneration,now)) {
                description.clear();
#ifdef GH_PACKAGED_STEAM_LIBRARY
                snapshot.reset();
#endif
            }
        }
#ifdef GH_PACKAGED_STEAM_LIBRARY
        if (source.Poll(now)) {
            if (!snapshot) ghstore::Request(source.app);
            auto page = ghstore::Snapshot(source.app);
            if (page && snapshot != page) {
                snapshot = std::move(page);
                description.setElided(GhUtf8ToW(snapshot->details.description).c_str());
            }
        }
#endif
        const wchar_t* fallback = source.app ? L"No store description available." : L"Local game on this console";
#ifdef GH_PACKAGED_STEAM_LIBRARY
        if (source.app && !snapshot) fallback = L"Loading game details…";
#endif
        return {name.c_str(),description.empty() ? fallback : description.c_str(),source.Art(now)};
    }
};

static int LuiBindingChoice(LuiBindingContext& context, const std::wstring& title, const std::wstring& status,
                            const std::vector<LuiBindingRow>& rows, int initial = 0)
{
    GhUiListVM vm;
    vm.chrome.title.setElided(title.c_str());
    vm.chrome.status.setElided(status.c_str());
    vm.chrome.addHint(GH_GLYPH_A,L"Select");
    vm.chrome.addHint(GH_GLYPH_B,L"Back");
    vm.emptyText.set(L"No configurable games");
    vm.emptySub.set(L"Install or add a game to configure its controller.");
    vm.count = int(rows.size());
    vm.sel = rows.empty() ? -1 : std::clamp(initial, 0, vm.count-1);
    vm.ctx = const_cast<std::vector<LuiBindingRow>*>(&rows);
    vm.fill = [](void* ctx, int i, GhUiRow& row) {
        const auto& item = (*static_cast<const std::vector<LuiBindingRow>*>(ctx))[i];
        row.title.setElided(item.label.c_str());
        row.right.setElided(item.value.c_str());
        row.appId = item.art;
    };
    ghinput::MenuController nav;
    for (;;) {
        const auto actions = ghinput::MenuController::Actions(LuiMenuPressed(nav));
        if (context.session != g_luiSteamAccountGeneration) return -1;
        if (actions & ghinput::Back) return -1;
        if (!rows.empty()) {
            if ((actions & ghinput::Up) && vm.sel > 0) --vm.sel;
            if ((actions & ghinput::Down) && vm.sel+1 < vm.count) ++vm.sel;
            if (actions & ghinput::Open) return vm.sel;
        }
        const auto* selected = context.game ? context.game :
            vm.sel < 0 ? nullptr : rows[vm.sel].game;
        const auto preview = selected ? context.Preview(*selected) : GhBindingGame{};
        g_lui.dc->BeginDraw();
        ghart::BeginFrame();
        GhUiPageBindings(vm,selected ? &preview : nullptr,!context.game);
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

static bool LuiPickBinding(LuiBindingContext& context, int src, bool combination, GhBind& action)
{
    std::vector<GhBind> targets{{}};
    if (GhSrcIsAnalog(src)) {
        for (int kind : {GH_TGT_MOUSE, GH_TGT_WASD, GH_TGT_ARROWS, GH_TGT_GAME_MOVE}) targets.push_back({kind,0});
    } else {
        for (int kind : {GH_TGT_GAME_JUMP, GH_TGT_WHEEL_UP, GH_TGT_WHEEL_DOWN, GH_TGT_MOUSE_LEFT,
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
    const int picked = LuiBindingChoice(context,GhSrcLabel(src),
        combination ? L"Choose the action for this combination." : L"Choose an action for this control.",rows,selection);
    if (picked < 0) return false;
    action = targets[picked];
    return true;
}

static bool LuiEditButtons(LuiBindingContext& context, GhInputProfile& profile, bool combinations)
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
        selected = LuiBindingChoice(context,combinations ? L"Button combinations" : L"Buttons and sticks",
            combinations ? L"Choose the button to press while holding a modifier." : L"Unbound controls pass through to the game.",rows,selected);
        if (selected < 0) return changed;
        if (!combinations) {
            changed |= LuiPickBinding(context,selected,false,profile.bind[selected]);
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
        const int picked = LuiBindingChoice(context,L"Hold this modifier",L"Tap the modifier alone to use its mapped action.",mods,current);
        if (picked < 0) continue;
        GhBind action = profile.combo[selected];
        if (picked && !LuiPickBinding(context,selected,true,action)) continue;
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

static bool LuiMeasureSticks(ghtune::Deadzones& result);
static bool LuiApplyDeadzones(GhInputProfile& profile, ghtune::Deadzones values) {
    const int left=profile.bind[GH_SRC_LS].kind, right=profile.bind[GH_SRC_RS].kind;
    const bool move=left==GH_TGT_WASD || left==GH_TGT_ARROWS || left==GH_TGT_GAME_MOVE;
    const bool look=right==GH_TGT_MOUSE;
    if (move) profile.dead=values.move;
    if (look) profile.lookDead=values.look;
    return move || look;
}

static bool LuiTuneController(LuiBindingContext& context, GhInputProfile& profile)
{
    bool changed = false;
    int chosen = 0;
    for (;;) {
        const int percent = (profile.dead*100+16383)/32767;
        chosen = LuiBindingChoice(context,L"Stick and menu settings",L"Use the D-pad or left stick in menus. Click the right stick for the pointer.",{
            {L"Look / pointer speed",std::to_wstring(profile.sens)+L"%"},
            {L"Movement deadzone",std::to_wstring(percent)+L"%"},
            {L"Invert vertical pointer",profile.invertY ? L"On" : L"Off"},
            {L"Controller menu focus",profile.menuNavigation ? L"On" : L"Off"},
            {L"Precision menu pointer",profile.precisionPointer ? L"On" : L"Off"},
            {L"Right-stick look deadzone",profile.lookDead<0 ? L"Same as movement" :
                std::to_wstring((profile.lookDead*100+16383)/32767)+L"%"},
            {L"Previous / next tab keys",profile.menuArrowTabs ? L"Left / Right" : L"Ctrl + Tab"},
            {L"Measure stick drift",L"Live calibration"}},chosen);
        if (chosen<0) return changed;
        if (chosen==2) profile.invertY = !profile.invertY;
        else if (chosen==3) profile.menuNavigation = !profile.menuNavigation;
        else if (chosen==4) profile.precisionPointer = !profile.precisionPointer;
        else if (chosen==6) profile.menuArrowTabs = !profile.menuArrowTabs;
        else if (chosen==7) {
            ghtune::Deadzones values{};
            if (!LuiMeasureSticks(values)) continue;
            if (!LuiApplyDeadzones(profile,values)) {
                LuiBindingChoice(context,L"Native sticks",L"This layout passes both sticks to the game. Use its own deadzone settings.",{{L"Back",L""}});
                continue;
            }
        }
        else {
            const int step = chosen==0 ? 5 : 2, start = chosen==0 ? 25 : 0, end = chosen==0 ? 200 : 90;
            std::vector<LuiBindingRow> values;
            if (chosen==5) values.push_back({L"Same as movement",L""});
            for (int i=start;i<=end;i+=step) values.push_back({std::to_wstring(i)+L"%",L""});
            const int i = LuiBindingChoice(context,chosen==0 ? L"Look / pointer speed" : chosen==5 ? L"Right-stick look deadzone" : L"Movement deadzone",
                chosen==0 ? L"100% is the default speed." : L"Lower values respond to smaller movements.",values,
                chosen==5 ? (profile.lookDead<0 ? 0 : 1+(profile.lookDead*100/32767+step/2)/step) :
                ((chosen==0 ? profile.sens : percent)-start+step/2)/step);
            if (i<0) continue;
            if (chosen==0) profile.sens = start+i*step;
            else if (chosen==5) profile.lookDead=i ? (start+(i-1)*step)*32767/100 : -1;
            else profile.dead = (start+i*step)*32767/100;
        }
        changed = true;
    }
}

static void LuiEditPlayerBindings(LuiBindingContext& context, const LauncherItem& game, GhInputScope scope, const std::wstring& dir,
                                  const ghtune::Deadzones* calibration=nullptr)
{
    const auto slash = game.guest.find_last_of(L"/\\");
    const auto base = game.guest.substr(slash==std::wstring::npos ? 0 : slash+1);
    const bool custom = game.source && !strcmp(game.source,"custom");
    const auto* title = custom ? nullptr : GhTitleMatch(base,game.app);
    if (!custom && !title && game.app) {
        for (const auto& candidate : GhTitles())
            if (candidate.steamAppId==game.app) { title=&candidate; break; }
    }
    GhInputProfile draft{};
    char saved[32]{};
    int enabled = 1;
    const bool found=scope.Load(saved,enabled) ||
        (scope.player==1 && GhInputReadActive(game.app ? game.app : GhInputHashDir(dir.c_str()),saved,32,&enabled));
    bool recommended=!found || !strcmp(saved,"title-default") || !GhInputLoadForTitle(saved,title,draft);
    auto loadRecommended=[&] {
        if (!title || !GhInputLoadForTitle(title->input.c_str(),title,draft)) GhInputBuiltinById(GhInputFallbackId(),draft);
        enabled=strcmp(draft.id,"builtin-off")!=0;
    };
    if (recommended) loadRecommended();
    else enabled=enabled && strcmp(draft.id,"builtin-off");
    const std::wstring heading = L"Player " + std::to_wstring(scope.player);
    bool customized = false;
    int choice = 0;
    std::wstring message = recommended ? L"Using the recommended game layout." :
        enabled ? L"Using this player's saved layout." : L"Saved layout is off. Native game controls are active.";
    if (calibration) {
        if (enabled && LuiApplyDeadzones(draft,*calibration)) {
            recommended=false;
            customized=true;
            choice=4;
            message=L"Measured deadzones are ready. Save this player layout to apply.";
        } else {
            message=L"Sticks are handled by the game. Choose a mapped layout to use Nexia deadzones.";
        }
    }
    for (;;) {
        choice = LuiBindingChoice(context,heading,message,{
            {L"Preset",draft.name},{L"Buttons and sticks",L""},{L"Button combinations",L""},
            {L"Stick and menu settings",L""},{L"Save and use for this game",L""},
            {L"Save without switching players",L""}},choice);
        if (choice<0) return;
        if (choice==0) {
            const char* presets[] = {"title-default","builtin-off","builtin-source","builtin-equipment","builtin-wasd","builtin-mouse","builtin-wasd-vgui","builtin-native-look"};
            const int p=LuiBindingChoice(context,L"Controller preset",L"Choose Recommended to follow this game's title profile.",{
                {L"Recommended for this game",L""},{L"Native game controls",L""},{L"Classic FPS + menus",L""},
                {L"Native + bumper wheel",L""},{L"WASD + mouse",L""},{L"Pointer",L""},{L"WASD + Source menus",L""},
                {L"Native + Half-Life look",L"Right stick as mouse"}});
            if (p>=0) {
                recommended=p==0;
                if (recommended) loadRecommended();
                else { GhInputLoadForTitle(presets[p],title,draft); enabled=p!=1; }
                customized=false;
            }
        } else if (choice<=3) {
            const bool edited = choice==3 ? LuiTuneController(context,draft) : LuiEditButtons(context,draft,choice==2);
            if (edited) { customized = true; recommended=false; enabled = 1; }
        } else {
            if (customized) {
                strcpy(draft.id,scope.ProfileId().c_str());
                swprintf(draft.name,32,L"Player %d layout",scope.player);
            }
            if ((!customized || GhInputSaveProfile(draft)) && scope.Store(recommended ? "title-default" : draft.id,enabled!=0) &&
                (choice==5 || scope.Activate())) {
                message = choice==4 ? L"Saved. This layout will be used at the next launch." : L"Player layout saved.";
                customized = false;
            } else message = L"Could not save this layout. Check local storage and try again.";
        }
    }
}

static void LuiOpenControllerBindings(const std::vector<LauncherItem>& games, const ghtune::Deadzones* calibration)
{
    std::vector<LuiBindingRow> rows;
    LuiBindingContext context;
    std::unordered_set<uint32_t> listed;
    for (const auto& game : games) {
        if (game.kind==LauncherItem::kPlaceholder || game.display.empty() ||
            (!game.app && game.guest.empty())) continue;
        if (game.app && !listed.insert(game.app).second) continue;
        const auto art = LuiBindingMediaAvailable(game) ? game.app : 0;
        rows.push_back({game.display,L"",&game,art});
    }
    int sel = 0;
    for (;;) {
        if (context.session != g_luiSteamAccountGeneration) return;
        context.game = nullptr;
        sel = LuiBindingChoice(context,calibration ? L"Apply stick calibration" : L"Controller bindings",
            L"Choose a game.",rows,sel);
        if (sel<0) return;
        context.game = rows[sel].game;
        const auto& game = *context.game;
        const auto slash = game.guest.find_last_of(L"/\\");
        const auto dir = game.guest.substr(0,slash==std::wstring::npos ? 0 : slash+1);
        GhInputScope scope{game.app ? game.app : ghcontrols::LocalKey(game.guest),game.app!=0,1};
        for (;;) {
            const int current = scope.Selected();
            const int player = LuiBindingChoice(context,L"Player layouts",L"Choose a personal layout for the local game controller.",{
                {L"Player 1",current==1 ? L"Active" : L""},{L"Player 2",current==2 ? L"Active" : L""}},current-1);
            if (player<0) break;
            scope.player = player+1;
            LuiEditPlayerBindings(context,game,scope,dir,calibration);
        }
    }
}

static void LuiOpenControllerBindings(const std::vector<LauncherItem>& games)
{
    LuiOpenControllerBindings(games,nullptr);
}
