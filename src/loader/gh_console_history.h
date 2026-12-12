// Local console tools. Recipients of shared diagnostics never receive history
// rows, restore points, save slot names, or the backup directory.
#pragma once
#include "gh_local_history.h"
#include "gh_save_points_io.h"

namespace ghconsolehistory {
struct Log {
    std::mutex mutex;
    bool loaded = false;
    std::vector<ghhistory::Row> rows;
    std::optional<size_t> active;

    std::wstring Path() const { return std::wstring(kLocalState) + L"NexiaLaunchHistory.bin"; }
    bool Load() {
        if (loaded) return true;
        std::string bytes;
        if (ghsaves::Read(Path(), 8 + ghhistory::MaxRuns * ghhistory::RowBytes, bytes))
            rows = ghhistory::Decode(ghsaves::Bytes(bytes));
        else if (GetFileAttributesW(Path().c_str()) != INVALID_FILE_ATTRIBUTES || !ghsaves::Missing(GetLastError()))
            return false; // Preserve an existing history file during a transient read failure.
        return loaded = true;
    }
    void Append(ghhistory::Row row, bool track) {
        if (rows.size() >= ghhistory::MaxRuns && active) {
            if (*active > 0) --*active; else active.reset();
        }
        ghhistory::Begin(rows, std::move(row));
        if (track) active = rows.size() - 1;
    }
    void Persist() const {
        if (!ghsaves::Atomic(Path(), ghsaves::Bytes(ghhistory::Encode(rows)), Path()+L".tmp"))
            Diag("HISTORY could not persist local launch history");
    }
};
static Log log;

struct MenuRow { std::wstring title, sub; };
inline int Choose(const std::wstring& title, const std::vector<MenuRow>& rows,
                  const wchar_t* empty, const std::wstring& caption, int focus = 0) {
    GhUiListVM vm;
    vm.chrome.title.setElided(title.c_str());
    if (!rows.empty()) vm.chrome.addHint(GH_GLYPH_A, L"Select");
    vm.chrome.addHint(GH_GLYPH_B, L"Back");
    vm.count = int(rows.size());
    vm.sel = vm.count ? std::clamp(focus, 0, vm.count - 1) : -1;
    vm.emptyText.setElided(empty);
    vm.detail.setElided(caption.c_str());
    vm.ctx = const_cast<MenuRow*>(rows.data());
    vm.fill = [](void* ctx, int index, GhUiRow& row) {
        const auto& item = static_cast<const MenuRow*>(ctx)[index];
        row.title.setElided(item.title.c_str());
        row.sub.setElided(item.sub.c_str());
    };
    ghinput::MenuController nav;
    for (;;) {
        const WORD key = LuiMenuPressed(nav);
        if (key & XINPUT_GAMEPAD_B) return -1;
        if (vm.count) {
            if (key & XINPUT_GAMEPAD_A) return vm.sel;
            const int cols = (std::max)(1, GhUiPageCols(vm));
            if (key & XINPUT_GAMEPAD_DPAD_UP) vm.sel = (std::max)(0, vm.sel-cols);
            if (key & XINPUT_GAMEPAD_DPAD_DOWN) vm.sel = (std::min)(vm.count-1, vm.sel+cols);
            if ((key & XINPUT_GAMEPAD_DPAD_LEFT) && vm.sel > 0) --vm.sel;
            if ((key & XINPUT_GAMEPAD_DPAD_RIGHT) && vm.sel+1 < vm.count) ++vm.sel;
        }
        g_lui.dc->BeginDraw(); GhUiPageList(vm); g_lui.dc->EndDraw();
        LuiPresent(); Sleep(16);
    }
}
inline bool Dialog(const std::wstring& title,const std::wstring& body,const std::wstring& note,
                   const wchar_t* confirm = nullptr) {
    GhUiModalVM vm;
    vm.overPage = false;
    vm.heading.setElided(title.c_str()); vm.body.setElided(body.c_str()); vm.note.setElided(note.c_str());
    vm.addChoice(confirm ? L"Cancel" : L"Back");
    if (confirm) vm.addChoice(confirm);
    vm.addHint(GH_GLYPH_A,L"Select"); vm.addHint(GH_GLYPH_B,L"Back");
    ghdialog::Focus focus; ghinput::MenuController nav;
    for (;;) {
        const auto command = focus.Apply(ghinput::MenuController::Actions(LuiMenuPressed(nav)), vm.choiceCount);
        if (command == ghdialog::Command::Back) return false;
        if (command == ghdialog::Command::Select) return confirm && focus.Row() == 1;
        vm.sel = focus.Row();
        g_lui.dc->BeginDraw(); GhUiPageModal(vm); g_lui.dc->EndDraw(); LuiPresent(); Sleep(16);
    }
}
inline std::wstring Date(uint64_t ticks) {
    FILETIME utc{DWORD(ticks), DWORD(ticks >> 32)}, local{};
    SYSTEMTIME time{};
    if (!FileTimeToLocalFileTime(&utc,&local) || !FileTimeToSystemTime(&local,&time)) return L"Unknown time";
    wchar_t text[40]{};
    swprintf_s(text,L"%04u-%02u-%02u  %02u:%02u:%02u",
        time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond);
    return text;
}
inline std::wstring Label(std::string_view name) {
    std::wstring label(name.begin(), name.end());
    std::replace(label.begin(),label.end(),L'_',L' ');
    if (!label.empty() && label.front() >= L'a' && label.front() <= L'z') label.front() -= L'a' - L'A';
    return label;
}
inline const wchar_t* Suggest(const ghsession::Result& r) {
    using namespace ghsession;
    if (r.reason == Reason::SteamLoginConfirmation || r.reason == Reason::SteamLoginConnect ||
        r.reason == Reason::SteamLoginDisconnect) return L"Check the console connection and try Steam again. You can browse saved game pages offline.";
    if (IsSteamSetupFailure(r.reason)) return L"Open Updates to check the Steam runtime, then check the Steam account in Settings and try again.";
    if (r.outcome == Outcome::Interrupted) return L"The launcher closed before recording a final result. Retry from the library to capture another run.";
    if (IsMissingImport(r.reason) || r.missingApi) return L"Send a report from Diagnostics with the game and the last stage shown here.";
    if (r.outcome == Outcome::LaunchFailed) return L"Verify the installed game files before trying again.";
    if (r.outcome == Outcome::Crash || r.outcome == Outcome::RuntimeFailed || r.outcome == Outcome::ErrorExit)
        return L"Try with mods disabled where supported. If it repeats, open Diagnostics to send a report.";
    if (NormalReturn(r.outcome)) return L"The session ended normally. You can launch the game again from its library page.";
    return L"Nexia has no confirmed exit result. Open Diagnostics if the issue repeats.";
}

inline const wchar_t* StatusText(ghsaves::Status status) {
    using enum ghsaves::Status;
    switch (status) {
    case Saved: return L"Restore point saved on this console.";
    case Same: return L"Your latest restore point already matches these saves.";
    case Empty: return L"No campaign save slots found yet.";
    case Restored: return L"Saved slots restored.";
    case InvalidPoint: return L"This restore point could not be verified.";
    case Interrupted: return L"Restore unfinished. Close transfers, check free space and retry.";
    default: return L"Could not access the campaign saves or backup storage.";
    }
}
template<class Work> ghsaves::Status SaveTask(const wchar_t* caption, Work work) {
    std::atomic<bool> done{false};
    ghsaves::Status result = ghsaves::Status::Unavailable;
    try {
        std::jthread worker([&] {
            try { result = work(); } catch (...) {}
            done.store(true);
        });
        while (!done.load()) { LuiDrawStatus(caption); LuiPresent(); Sleep(16); }
        worker.join();
    } catch (...) {}
    return result;
}
} // namespace ghconsolehistory

static void LuiHistoryBegin(uint32_t app,const ghsession::Result& result) noexcept {
    try {
        auto& log = ghconsolehistory::log;
        std::lock_guard lock(log.mutex);
        if (!log.Load()) return;
        const uint64_t localKey = app ? 0 : ghhistory::LocalKey(g_launcherSelectedGuest);
        log.Append({app,result,localKey}, true); log.Persist();
    } catch (...) {}
}
static void LuiHistoryUpdate(const ghsession::Result& result,bool final) noexcept {
    try {
        auto& log = ghconsolehistory::log;
        std::lock_guard lock(log.mutex);
        if (!log.active) return;
        log.rows[*log.active].result = result;
        if (final) log.active.reset();
        log.Persist();
    } catch (...) {}
}
#ifdef GH_PACKAGED_STEAM_LIBRARY
static void LuiLocalSteamFailure(uint32_t app,ghsession::Reason reason) noexcept {
    if (!app || !ghsession::IsSteamSetupFailure(reason)) return;
    try {
        ghsession::Result result;
        result.outcome = ghsession::Outcome::LaunchFailed; result.reason = reason;
        result.title = ghsession::KnownTitle(app); result.packageVersion = GhOwnPackageVersion();
        result.recordedAtSeconds = ghsaves::Now()/10000000;
        auto& log = ghconsolehistory::log;
        std::lock_guard lock(log.mutex);
        if (!log.Load()) return;
        log.Append({app,result},false); log.Persist();
    } catch (...) {}
}
#endif

static void LuiLaunchHistory(const std::vector<LauncherItem>& games) {
    using namespace ghconsolehistory;
    std::vector<ghhistory::Row> runs;
    {
        auto& history = ghconsolehistory::log;
        std::lock_guard lock(history.mutex);
        history.Load();
        runs.assign(history.rows.rbegin(),history.rows.rend());
    }
    std::vector<MenuRow> rows;
    for (const auto& run : runs) {
        const auto g = std::find_if(games.begin(),games.end(),[&](const auto& g){
            return run.app ? g.app == run.app : !g.app && run.localKey && ghhistory::LocalKey(g.guest)==run.localKey;
        });
        const auto* profile = LuiSteamInstallTitle(run.app);
        std::wstring title = g != games.end() ? g->display : profile ? GhUtf8ToW(profile->name) :
            run.app ? L"Steam game " + std::to_wstring(run.app) : L"Local game";
        const auto& r = run.result;
        rows.push_back({std::move(title), Date(r.recordedAtSeconds*10000000) + L"  ·  " +
                        Label(ghsession::Name(r.outcome,ghsession::OutcomeNames))});
    }
    int focus = 0;
    while ((focus = Choose(L"Launch history",rows,L"No recorded launches yet",L"Latest 24 launches on this console.",focus)) >= 0) {
        const auto& r = runs[focus].result;
        std::wstring detail = rows[focus].sub + L"\nLast stage: ";
        detail += ghsession::IsSteamSetupFailure(r.reason) ? L"Steam setup or sign-in" : Label(ghsession::Name(r.phase,ghsession::PhaseNames));
        if (r.reason != ghsession::Reason::None) detail += L"\n" + Label(ghsession::Name(r.reason,ghsession::ReasonNames));
        if (r.hasExitCode) detail += L"\nExit code " + std::to_wstring(r.exitCode);
        if (r.exceptionCode) {
            wchar_t code[16]{}; swprintf_s(code,L"0x%08X",r.exceptionCode); detail += L"\nException " + std::wstring(code);
        }
        Dialog(rows[focus].title,detail,Suggest(r));
    }
}

static bool LuiAutomaticSavePoint(const std::wstring& guest,uint32_t app,bool beforeLaunch) {
    using namespace ghconsolehistory;
    const auto target = ghsaves::Managed(app,guest,kLocalState,kDevRoot);
    if (!target.app) return true;
    ghsaves::Store store;
    if (!store.Bind(kLocalState,target,false)) {
        if (beforeLaunch && store.privateReady && GetFileAttributesW(store.Journal().c_str()) != INVALID_FILE_ATTRIBUTES) {
            Dialog(L"Unfinished save restore",L"Nexia could not open the game to finish restoring its saves.",L"Check the installation and reopen Save backups.");
            return false;
        }
        return true;
    }
    if (g_luiTransfer.Active(app)) {
        if (beforeLaunch && GetFileAttributesW(store.Journal().c_str()) != INVALID_FILE_ATTRIBUTES) {
            Dialog(L"Campaign saves",L"Finish this game's transfer before continuing its unfinished restore.",L"Your restore points are saved on this console.");
            return false;
        }
        return true;
    }
    const auto recovered = store.Recover(app);
    if (recovered == ghsaves::Status::Interrupted) {
        if (beforeLaunch) Dialog(L"Unfinished save restore",StatusText(recovered),L"Open Save backups for this game to retry or keep its current slots.");
        return !beforeLaunch;
    }
    if (!store.liveExists || recovered == ghsaves::Status::Changed) return true;
    const auto result = SaveTask(L"Checking campaign saves…",[&]{ return store.Capture(app); });
    if (result == ghsaves::Status::Saved) g_consoleNotices.Post(ghconsole::Event::Saved,GetTickCount64());
    if (result == ghsaves::Status::Unavailable) Diag("SAVES could not create automatic restore point");
    return true;
}

static void LuiSaveBackups(const std::vector<LauncherItem>& games) {
    using namespace ghconsolehistory;
    using ghsaves::Status;
    std::vector<MenuRow> titles;
    std::vector<ghsaves::Target> targets;
    for (const auto& game : games) {
        if (!game.localSteamMedia || game.incomplete || game.kind != LauncherItem::kLaunch) continue;
        auto target = ghsaves::Managed(game.app,game.guest,kLocalState,kDevRoot);
        if (!target.app) continue;
        titles.push_back({game.display,L"Local campaign saves"});
        targets.push_back(std::move(target));
    }
    int focus = 0;
    while ((focus = Choose(L"Save backups",titles,L"No supported campaigns installed",
             L"Half-Life, Half-Life 2 and Portal. Up to four restore points per game.",focus)) >= 0) {
        const auto& target = targets[focus];
        const auto& name = titles[focus].title;
        ghsaves::Store store;
        if (g_luiTransfer.Active(target.app) || !store.Bind(kLocalState,target,true)) {
            Dialog(name,L"Campaign saves unavailable.",L"Finish installing or repairing the game, then open Save backups again.");
            continue;
        }
        std::wstring caption = L"Saved before launch and after a normal return when campaign slots have changed.";
        int selected = 0;
        for (;;) {
            const auto recovered = store.Recover(target.app);
            if (recovered == Status::Interrupted || recovered == Status::Changed) {
                const auto* body = recovered == Status::Changed ? L"An unfinished restore belongs to an earlier installation." : StatusText(recovered);
                if (Dialog(name,body,L"Keeping current slots ends the unfinished restore. Earlier points remain available.",L"Keep current slots")) {
                    if (!DeleteFileW(store.Journal().c_str())) Dialog(name,L"Could not end the unfinished restore.",L"Check local storage and retry.");
                }
                break;
            }
            const auto points = store.Points();
            std::vector<MenuRow> choices{{L"Back up now",L"Create a point if any slots have changed"}};
            for (const auto id : points) choices.push_back({Date(id),L"Restore campaign slots from this point"});
            selected = Choose(name,choices,L"",caption,selected);
            if (selected < 0) break;
            if (selected == 0) {
                caption = StatusText(SaveTask(L"Backing up campaign saves…",[&]{ return store.Capture(target.app); }));
                continue;
            }
            if (!Dialog(L"Restore campaign saves?",Date(points[selected-1]),L"Nexia backs up the current slots first. Matching slots are replaced. Other slots stay.",L"Restore")) continue;
            caption = StatusText(SaveTask(L"Restoring campaign saves…",[&]{ return store.Apply(target.app,points[selected-1],false); }));
        }
    }
}
