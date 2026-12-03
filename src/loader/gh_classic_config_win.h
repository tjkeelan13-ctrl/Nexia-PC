// This instance belongs to one guest. An outstanding read can only publish
// into its own instance after a different game starts.
#pragma once
struct GhClassicConfig {
    std::array<std::wstring,2> paths;
    int lastPath=-1;
    uint64_t lastWrite=0;
    DWORD lastSize=0;
    bool missingLastTime=false;
    std::atomic<bool> reading{}, attempted{};
    ULONGLONG nextCheck{};
    std::atomic<std::shared_ptr<const ghclassic::Keys>> keys{};

    void Refresh() {
        for (int i=0;i<int(paths.size());++i) {
            const auto& path=paths[i];
            if (path.empty()) continue;
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data)) {
                const auto error=GetLastError();
                if (error!=ERROR_FILE_NOT_FOUND && error!=ERROR_PATH_NOT_FOUND) return;
                continue;
            }
            missingLastTime=false;
            const uint64_t write=(uint64_t(data.ftLastWriteTime.dwHighDateTime)<<32)|data.ftLastWriteTime.dwLowDateTime;
            if (lastPath==i && lastWrite==write && lastSize==data.nFileSizeLow) return;
            if (data.nFileSizeHigh || !data.nFileSizeLow || data.nFileSizeLow>256*1024) return;
            std::vector<uint8_t> bytes;
            // Exclusive of writers. A half-written file leaves the last good snapshot active.
            if (!ghrepo::ReadFileAll(path,bytes,256*1024) || bytes.size()!=data.nFileSizeLow) return;
            auto parsed=ghclassic::ReadConfig({reinterpret_cast<const char*>(bytes.data()),bytes.size()});
            keys.store(std::make_shared<const ghclassic::Keys>(parsed));
            lastPath=i; lastWrite=write; lastSize=data.nFileSizeLow;
            return;
        }
        // Allow an engine to rename its temporary config into place. A deletion
        // persisting across two checks restores the game's default keyboard map.
        if (missingLastTime && lastPath>=0) { keys.store(nullptr); lastPath=-1; }
        missingLastTime=true;
    }
};
static std::shared_ptr<GhClassicConfig> g_classicConfig;

static void CALLBACK GhClassicRead(PTP_CALLBACK_INSTANCE, void* context)
{
    std::unique_ptr<std::shared_ptr<GhClassicConfig>> own(static_cast<std::shared_ptr<GhClassicConfig>*>(context));
    try { (*own)->Refresh(); } catch (...) {}
    (*own)->attempted.store(true);
    (*own)->reading.store(false);
}

static ghclassic::Keys GhClassicGameKeys(ULONGLONG now)
{
    const auto& state=g_classicConfig;
    if (!state) return ghclassic::DefaultKeys;
    if (now>=state->nextCheck) {
        state->nextCheck=now+2000;
        if (!state->reading.exchange(true)) {
            auto* own=new(std::nothrow) std::shared_ptr<GhClassicConfig>(state);
            if (!own || !TrySubmitThreadpoolCallback(GhClassicRead,own,nullptr)) {
                delete own;
                state->attempted.store(true);
                state->reading.store(false);
            }
        }
    }
    const auto keys=state->keys.load();
    return keys ? *keys : state->attempted.load() ? ghclassic::DefaultKeys : ghclassic::Keys{};
}

static void GhClassicStartConfig(const GhTitle* title,const wchar_t* guestDir)
{
    g_classicConfig.reset();
    if (!title || !guestDir || g_customRun || (title->steamAppId!=70 && title->steamAppId!=4000)) return;
    const bool gmod=title->steamAppId==4000;
    const wchar_t* relative=gmod ? L"garrysmod\\cfg\\config.cfg" : L"valve\\config.cfg";
    std::wstring root=g_guestRootDir.empty() ? guestDir : g_guestRootDir;
    constexpr std::wstring_view suffix=L"bin\\win64\\";
    if (gmod && root.size()>=suffix.size() && _wcsicmp(root.c_str()+root.size()-suffix.size(),suffix.data())==0)
        root.resize(root.size()-suffix.size());
    auto state=std::make_shared<GhClassicConfig>();
    state->paths[0]=GhResolveGuestFilePath(relative);
    state->paths[1]=GhResolveGuestFilePath((root+relative).c_str());
    if (state->paths[0]==state->paths[1]) state->paths[1].clear();
    // Game input starts at PC defaults. The first input poll schedules a read
    // only if the selected profile actually follows game actions.
    state->nextCheck=0;
    g_classicConfig=std::move(state);
}
