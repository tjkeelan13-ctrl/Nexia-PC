// Included by launcher_ui.h after the package, runtime and library helpers.
#pragma once
#include "gh_storage_usage.h"

namespace luiconsolefiles {
struct Row { std::wstring title, sub; };
inline void Draw(GhUiListVM& vm)
{
    g_lui.dc->BeginDraw();
    GhUiPageList(vm);
    g_lui.dc->EndDraw();
    LuiPresent();
    Sleep(16);
}
inline void Navigate(WORD pressed, int count, int& row)
{
    if ((pressed & XINPUT_GAMEPAD_DPAD_UP) && row > 0) --row;
    if ((pressed & XINPUT_GAMEPAD_DPAD_DOWN) && row + 1 < count) ++row;
}
inline void Rows(GhUiListVM& vm, std::vector<Row>& rows)
{
    vm.count = static_cast<int>(rows.size());
    vm.ctx = &rows;
    vm.fill = [](void* ctx, int i, GhUiRow& out) {
        const auto& r = (*static_cast<const std::vector<Row>*>(ctx))[i];
        out.title.setElided(r.title.c_str());
        out.sub.setElided(r.sub.c_str());
    };
}

struct TravelTitle {
    std::wstring name, guest, blocked;
    uint32_t app = 0;
    bool installed = false, incomplete = false, steam = false, required = false, media = false;
};
struct TravelFiles { bool checked = false, executable = false, cover = false, hero = false, page = false; };
enum class Runtime { Checking, Verified, Missing, Unknown };

inline Runtime CheckRuntime(const std::atomic<bool>& stop)
{
#ifdef GH_PACKAGED_STEAM_LIBRARY
    const auto bridge = LuiPackagedSteamDir();
    if (bridge.empty() || !LuiGuestOnDisk(bridge + L"steam_api64.dll")) return Runtime::Missing;
    // Follow Play's order without invoking its import, repair or download paths.
    const auto st = ghrepo::LoadState(std::wstring(kLocalState) + L"gh_packages\\");
    if (const auto* p = ghrepo::FindInstalled(st, ghsteamlib::kSteamPackage);
        p && p->type == "addon" && !stop && !LuiVerifiedSteamDir(*p).empty()) return Runtime::Verified;
    for (const auto& dir : {std::wstring(kDevRoot) + ghsteamrt::kDirectory,
                            std::wstring(kDevRoot) + ghsteamrt::kRepairDirectory,
                            std::wstring(kLocalState) + ghsteamrt::kPrivateDirectory,
                            std::wstring(kLocalState) + ghsteamrt::kRecoveryDirectory}) {
        if (stop) return Runtime::Unknown;
        const auto contents = ghsteamrt::Inspect(dir, ghsteamrt::kLibraries);
        if (ghsteamrt::VerifiedSlot(dir, contents, ghsteamrt::kLibraries, [&] { return stop.load(); }))
            return Runtime::Verified;
    }
    return Runtime::Missing;
#else
    (void)stop;
    return Runtime::Unknown;
#endif
}

inline TravelFiles CheckTitle(const TravelTitle& game)
{
    TravelFiles files;
    files.executable = game.installed && LuiGuestOnDisk(game.guest);
    if (game.media) {
        for (const auto& root : {std::wstring(kDevRoot), std::wstring(kLocalState)}) {
            const auto dir = root + L"gh_art\\";
            files.cover |= ghart::StoredImage(dir + ghart::LocalName(game.app, GH_ART_COVER));
            files.hero |= ghart::StoredImage(dir + ghart::LocalName(game.app, GH_ART_HERO));
        }
#ifdef GH_PACKAGED_STEAM_LIBRARY
        bool fresh = false;
        files.page = ghstore::ReadCached(game.app, fresh).saved;
#endif
    }
    files.checked = true;
    return files;
}

struct TravelJob {
    std::vector<TravelTitle> titles;
    std::vector<TravelFiles> files;
    std::atomic<bool> stop{false};
    Runtime runtime = Runtime::Checking;
    bool failed = false, qr = false;
    size_t priority = 0;
    std::mutex mu;
    std::condition_variable wake;

    void Run()
    {
        // Check the highlighted title first, then a bounded slice in library
        // order. Every other title is checked when focused, even in huge libraries.
        size_t next = 0;
        const size_t background = (std::min)(size_t(256), titles.size());
        for (;;) {
            std::unique_lock lock(mu);
            if (stop) return;
            if (priority < titles.size() && !files[priority].checked) {
                const auto i = priority;
                lock.unlock();
                const auto facts = CheckTitle(titles[i]);
                lock.lock();
                files[i] = facts;
                continue;
            }
            if (runtime == Runtime::Checking) {
                lock.unlock();
                const auto value = CheckRuntime(stop);
                lock.lock();
                runtime = value;
                continue;
            }
            if (next < background) {
                const auto i = next++;
                if (files[i].checked) continue;
                lock.unlock();
                const auto facts = CheckTitle(titles[i]);
                lock.lock();
                files[i] = facts;
                continue;
            }
            wake.wait(lock, [&] { return stop || (priority < titles.size() && !files[priority].checked); });
        }
    }
};

inline const wchar_t* Status(const TravelTitle& game, const TravelFiles& files, Runtime rt, bool qr)
{
    if (!files.checked) return L"Checking local files";
    using ghstorage::Travel;
    switch (ghstorage::OfflineStatus(game.installed, game.incomplete, files.executable, !game.blocked.empty(),
                                    game.steam, qr, game.required, rt == Runtime::Verified)) {
    case Travel::Finish: return L"Finish installation before travel";
    case Travel::Install: return L"Download before travel";
    case Travel::Executable: return L"Game executable missing";
    case Travel::Blocked: return game.blocked.c_str();
    case Travel::SignIn: return L"Scan the Steam QR code while online";
    case Travel::Runtime: return rt == Runtime::Checking ? L"Checking the required runtime" :
                                 rt == Runtime::Unknown ? L"Required runtime unverified" : L"Repair the required Steam runtime";
    case Travel::OnlineSteam: return L"Requires Steam services at launch";
    case Travel::OptionalSteam: return L"May offer offline play. Test before travel.";
    case Travel::Local: return L"Local executable present. Test before travel.";
    }
    return L"Offline play unverified";
}

inline std::wstring Size(uint64_t bytes)
{
    constexpr const wchar_t* units[] = {L"B", L"KiB", L"MiB", L"GiB", L"TiB"};
    size_t i = 0;
    double value = static_cast<double>(bytes);
    while (value >= 1024 && i < 4) { value /= 1024; ++i; }
    wchar_t buf[48];
    swprintf(buf, 48, i ? L"%.1f %ls" : L"%.0f %ls", value, units[i]);
    return buf;
}

// Inspect only the managed install marker. An interrupted install often has
// no usable EXE and need not have made it into the visible game library yet.
inline bool PartialInstall(const std::filesystem::path& folder)
{
    const auto marker = folder / L"gh_install.txt";
    HANDLE file = CreateFileW(marker.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        return error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    char bytes[81]{};
    DWORD size = 0;
    const bool read = GetFileInformationByHandle(file, &info) &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) &&
        ReadFile(file, bytes, sizeof(bytes), &size, nullptr);
    CloseHandle(file);
    return !read || !ghdl::complete_install_record(std::string_view(bytes, size));
}
} // namespace luiconsolefiles

static void LuiTravelCheck(const std::vector<LauncherItem>& games)
{
    using namespace luiconsolefiles;
    auto job = std::make_shared<TravelJob>();
#ifdef GH_PACKAGED_STEAM_LIBRARY
    job->qr = LuiSteamQrRequired() || ghconsolelogin::QrRequired(kLocalState);
#endif
    for (const auto& it : games) {
        if (it.kind == LauncherItem::kPlaceholder) continue;
        const auto* title = LuiTitleFor(it);
        const bool required = title && std::find(title->services.begin(), title->services.end(),
                                       ghsteamlib::kSteamPackage) != title->services.end();
        const bool steam = it.app || (title && title->steamAppId) || required;
        const bool media = it.app && (it.localSteamMedia || g_luiOwnedApps.count(it.app));
        job->titles.push_back({it.display, it.guest, it.blocked, it.app, it.kind == LauncherItem::kLaunch,
                               it.incomplete, steam, required, media});
    }
    if (!job->titles.empty()) {
        job->files.resize(job->titles.size());
        try {
            std::thread([job] {
                try { job->Run(); }
                catch (...) { std::lock_guard lock(job->mu); job->failed = true; }
            }).detach();
        } catch (...) { job->failed = true; }
    }
    ghinput::MenuController nav;
    int game = 0, detail = 0;
    bool open = false;
    for (;;) {
        const WORD pressed = LuiMenuPressed(nav);
        if (pressed & XINPUT_GAMEPAD_B) {
            if (open) open = false;
            else break;
        } else if (!job->titles.empty()) {
            if (!open) Navigate(pressed, static_cast<int>(job->titles.size()), game);
            if (pressed & XINPUT_GAMEPAD_A) { if (!open) detail = 0; open = true; }
        }
        GhUiListVM vm;
        vm.chrome.title.setElided(open ? job->titles[game].name.c_str() : L"Travel check");
        vm.chrome.addHint(GH_GLYPH_B, L"Back");
        std::vector<Row> rows;
        {
            std::lock_guard lock(job->mu);
            if (job->priority != static_cast<size_t>(game)) { job->priority = game; job->wake.notify_one(); }
            if (!open) {
                vm.chrome.addHint(GH_GLYPH_A, L"Check game");
                vm.chrome.status.set(job->failed ? L"Local checks interrupted. Reopen to retry." : L"Offline launch and saved game pages");
                vm.count = static_cast<int>(job->titles.size());
                vm.sel = game;
                vm.ctx = job.get();
                vm.fill = [](void* ctx, int i, GhUiRow& out) {
                    auto& j = *static_cast<TravelJob*>(ctx);
                    std::lock_guard lock(j.mu);
                    out.title.setElided(j.titles[i].name.c_str());
                    out.sub.setElided(j.files[i].checked ? Status(j.titles[i], j.files[i], j.runtime, j.qr) : L"Select to check");
                };
                vm.emptyText.set(L"No games in this library");
                vm.emptySub.set(L"Install a local game or sign in to see owned titles.");
            } else {
                const auto& t = job->titles[game];
                const auto f = job->files[game];
                const auto saved = [&](bool present) { return !t.media ? L"No linked Steam media" :
                    !f.checked ? L"Checking" : present ? L"Saved on this console" : L"Missing from cache"; };
                const auto rt = job->runtime;
                vm.chrome.status.setElided(job->failed ? L"Local checks interrupted. Reopen to retry." : Status(t, f, rt, job->qr));
                rows = {{L"Game executable", !f.checked ? L"Checking" : f.executable ? L"Present" : L"Missing"},
                        {L"Steam runtime", !t.steam ? L"Not requested by Nexia" : rt == Runtime::Checking ? L"Checking installed files" :
                         rt == Runtime::Verified ? L"Verified on this console" : rt == Runtime::Missing ? L"No verified installation" : L"Unverified"},
                        {L"Cover art", saved(f.cover)}, {L"Background art", saved(f.hero)}, {L"Store details", saved(f.page)},
                        {L"Offline play", L"Test a launch offline before travel. Trailers and multiplayer need a connection."}};
                Rows(vm, rows);
                Navigate(pressed, vm.count, detail);
                vm.sel = detail;
            }
        }
        Draw(vm);
    }
    { std::lock_guard lock(job->mu); job->stop = true; }
    job->wake.notify_one();
}

static int LuiStorageManager(const std::vector<LauncherItem>& games)
{
    using namespace luiconsolefiles;
    struct Job { std::atomic<bool> stop{false}, done{false}; ghstorage::Usage usage; bool failed = false; };
    auto job = std::make_shared<Job>();
    std::vector<int> installed;
    std::vector<Row> gameRows;
    std::set<std::wstring> incomplete;
    for (size_t i = 0; i < games.size(); ++i) {
        const auto& it = games[i];
        if (it.incomplete) incomplete.insert(ghstorage::Lower(LuiInstallFolder(it)));
        if (it.kind != LauncherItem::kLaunch || it.guest.empty()) continue;
        installed.push_back(static_cast<int>(i));
        gameRows.push_back({it.display, it.incomplete ? L"Incomplete installation" : L"Open game page"});
    }
    try {
        std::thread([job, incomplete = std::move(incomplete)] {
            try {
                using namespace ghstorage;
                const fs::path dev(kDevRoot), local(kLocalState);
                const std::vector<Root> roots{
                    {dev / L"gh_games", RootKind::Games}, {local / L"game", RootKind::Games},
                    {local / L"gh_games", RootKind::Games},
                    {dev / L"gh_custom", RootKind::Custom}, {dev / L"gh_saves", RootKind::Saves},
                    {local / L"NexiaSaveBackups", RootKind::Backups},
                    {local / L"gamedata", RootKind::Saves}, {dev / L"gh_art", RootKind::Cache},
                    {local / L"gh_art", RootKind::Cache}, {dev / L"gh_store", RootKind::Cache},
                    {local, RootKind::LoosePageCache}, {dev / L"ghbake", RootKind::ShaderCache}};
                job->usage = Measure(roots, [&](const fs::path& path) {
                    return incomplete.contains(Lower(path.wstring())) || PartialInstall(path);
                }, job->stop);
            } catch (...) { job->failed = true; }
            job->done = true;
        }).detach();
    } catch (...) { job->failed = true; job->done = true; }
    ghinput::MenuController nav;
    int row = 0, gameRow = 0, result = -1;
    bool library = false;
    constexpr const wchar_t* labels[] = {L"Game files", L"Workshop content", L"Known save folders",
                                         L"Incomplete installs", L"Artwork and game-page caches", L"Compiled shader cache",
                                         L"Local save backups"};
    static_assert(std::size(labels) == static_cast<size_t>(ghstorage::Area::Count));
    for (;;) {
        const WORD pressed = LuiMenuPressed(nav);
        if (pressed & XINPUT_GAMEPAD_B) { if (library) library = false; else break; }
        else if (pressed & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_DPAD_LEFT)) library = false;
        else if (pressed & (XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_DPAD_RIGHT)) library = true;
        else if (pressed & XINPUT_GAMEPAD_A) {
            if (library && !installed.empty()) { result = installed[gameRow]; break; }
            if (!library && row == static_cast<int>(std::size(labels))) library = true;
        }
        GhUiListVM vm;
        vm.chrome.title.set(library ? L"Storage / Installed games" : L"Storage / Usage");
        vm.chrome.addHint(GH_GLYPH_B, L"Back");
        vm.chrome.addHint(GH_GLYPH_LB, L"Usage");
        vm.chrome.addHint(GH_GLYPH_RB, L"Games");
        std::vector<Row> usageRows;
        if (library) {
            Rows(vm, gameRows);
            Navigate(pressed, vm.count, gameRow);
            vm.sel = gameRow;
            vm.emptyText.set(L"No installed games");
        } else {
            const bool done = job->done.load();
            for (size_t i = 0; i < std::size(labels); ++i)
                usageRows.push_back({labels[i], !done ? L"Measuring" : job->failed ? L"Unavailable" : Size(job->usage.bytes[i])});
            usageRows.push_back({L"Manage installed games", L"Choose a game to open its page"});
            Rows(vm, usageRows);
            Navigate(pressed, vm.count, row);
            vm.sel = row;
            vm.chrome.status.set(!done ? L"Measuring local folders in the background" : job->failed ? L"Scan interrupted. Reopen Storage to retry." :
                                 job->usage.limited || job->usage.skipped ? L"Partial totals. Some entries were skipped." : L"File sizes in Nexia-managed folders");
            vm.detail.set(L"USB games and saves outside known folders are excluded.");
        }
        if (library ? !installed.empty() : row == static_cast<int>(std::size(labels)))
            vm.chrome.addHint(GH_GLYPH_A, L"Open");
        Draw(vm);
    }
    job->stop = true;
    return result;
}
