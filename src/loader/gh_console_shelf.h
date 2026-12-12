// Native console tools, pins and Quick Play. Included after the individual panels.
#pragma once
static std::wstring LuiShelfFile() { return std::wstring(kLocalState) + L"NexiaHome.dat"; }
static ghhome::Shelf LuiReadShelf()
{
    ghhome::Shelf data;
    std::string bytes;
    if (ghmods::ReadAll(LuiShelfFile(),bytes,8192)) data.Load(bytes);
    return data;
}
static std::string LuiShelfKey(uint32_t app, const std::wstring& guest)
{
    if (app) return "g"+std::to_string(app);
    if (guest.empty()) return {};
    const auto digest = ghrepo::Sha256Hex(guest.data(),guest.size()*sizeof(wchar_t));
    return digest.empty() ? std::string() : "l"+digest;
}
static void LuiRecordLocalPlay(uint32_t app, const std::wstring& guest)
{
    const auto key = LuiShelfKey(app,guest);
    const auto now = ::time(nullptr);
    if (key.empty() || now <= 0) return;
    auto data = LuiReadShelf();
    data.Played(key,static_cast<uint64_t>(now));
    ghrepo::WriteFileAtomic(LuiShelfFile(),data.Save());
}

enum class LuiTool { Travel, Storage, Backups, History, Display, Sticks, Bindings, Settings, Updates };
struct LuiToolEntry {
    LuiTool action;
    const char* key;
    const wchar_t* title;
    const wchar_t* hint;
};
static constexpr LuiToolEntry kLuiTools[] = {
    {LuiTool::Travel, "travel", L"Travel check", L"Games, artwork and runtime"},
    {LuiTool::Storage, "storage", L"Storage manager", L"Space and installed content"},
    {LuiTool::Backups, "saves", L"Save backups", L"Local recovery points"},
    {LuiTool::History, "history", L"Launch history", L"Recent stages and recovery"},
    {LuiTool::Display, "display", L"Graphics profiles", L"Game resolution and auto tuning"},
    {LuiTool::Sticks, "sticks", L"Stick calibration", L"Check drift and adjust deadzones"},
    {LuiTool::Bindings, "bindings", L"Controller bindings", L"Game and player layouts"},
    {LuiTool::Settings, "settings", L"Settings", L"Appearance, controls and diagnostics"},
    {LuiTool::Updates, "updates", L"Updates", L"Packages and Steam runtime"}
};
struct LuiHomeCard {
    std::string key;
    std::wstring label;
    int row = -1, tool = -1;
    bool workshop = false;
};
struct LuiShelf {
    ghhome::Shelf data;
    std::vector<LuiHomeCard> recents, pins;
    bool active = false, favorites = false;
    int selected = 0;

    const std::vector<LuiHomeCard>& Cards() const { return favorites ? pins : recents; }
    int First() const { return (selected / 5)*5; }
    void Clamp() { selected = std::clamp(selected,0,(std::max)(0,int(Cards().size())-1)); }
    bool Restore(const std::string& key,bool pinsMode) {
        const auto& cards = pinsMode ? pins : recents;
        for (int i=0; i<int(cards.size()); ++i) {
            if (cards[i].key!=key) continue;
            favorites=pinsMode;
            active=true;
            selected=i;
            return true;
        }
        return false;
    }
    void Load(const std::vector<LauncherItem>& games) {
        const auto focus = active && !Cards().empty() ? Cards()[selected].key : std::string{};
        data = LuiReadShelf();
        recents.clear();
        pins.clear();
        std::vector<ghhome::Entry> entries;
        std::map<std::string,int> lookup;
        for (int i=0; i<int(games.size()); ++i) {
            const auto& g = games[i];
            if (g.kind == LauncherItem::kPlaceholder) continue;
            const auto key = LuiShelfKey(g.app,g.guest);
            if (key.empty()) continue;
            if (data.Pinned(key) && (!lookup.count(key) || g.kind == LauncherItem::kLaunch)) lookup[key] = i;
            if (g.app && data.Pinned("w"+std::to_string(g.app)) && LuiWorkshopTitle(g))
                lookup["w"+std::to_string(g.app)] = i;
            if (g.kind != LauncherItem::kLaunch || g.incomplete || !g.blocked.empty() || g.guest.empty()) continue;
            const auto played = data.Last(key,g.lastPlayed);
            if (played && !LuiGuestTransferApp(g)) entries.push_back({key,i,played});
        }
        for (int i : ghhome::Recent(std::move(entries))) {
            const auto& g = games[i];
            recents.push_back({LuiShelfKey(g.app,g.guest),g.display,i});
        }
        for (const auto& key : data.pins) {
            if (auto it=lookup.find(key); it!=lookup.end()) {
                const bool mods = key.front()=='w';
                pins.push_back({key,mods ? L"Loadouts · "+games[it->second].display : games[it->second].display,it->second,-1,mods});
            }
            for (int i=0; i<int(std::size(kLuiTools)); ++i)
                if (key == kLuiTools[i].key) pins.push_back({key,kLuiTools[i].title,-1,i});
        }
        Clamp();
        if (!focus.empty() && !Restore(focus,favorites)) active=false;
    }
    bool Toggle(const std::string& key, const std::vector<LauncherItem>& games) {
        auto next = data;
        if (!next.Toggle(key) || !ghrepo::WriteFileAtomic(LuiShelfFile(),next.Save())) return false;
        Load(games);
        return true;
    }
    void Edit(const std::vector<LauncherItem>& games) {
        LuiBindingContext context;
        int current = 0;
        std::wstring status = L"Select to pin or unpin. Game pages also have a pin option.";
        for (;;) {
            std::vector<LuiBindingRow> rows;
            std::vector<std::string> keys;
            std::unordered_set<std::string> seen;
            auto add = [&](const std::string& key,const std::wstring& text,const wchar_t* hint) {
                if (key.empty() || !seen.insert(key).second) return;
                keys.push_back(key);
                rows.push_back({text,data.Pinned(key) ? L"Pinned" : hint});
            };
            for (const auto& pin : pins) add(pin.key,pin.label,L"");
            for (const auto& key : data.pins) add(key,L"Unavailable shortcut",L"");
            for (const auto& t : kLuiTools) add(t.key,t.title,L"Console tool");
            for (const auto& g : games)
                if (g.app && LuiWorkshopTitle(g)) add("w"+std::to_string(g.app),L"Loadouts · "+g.display,L"Workshop");
            for (const auto& g : games)
                if (g.kind!=LauncherItem::kPlaceholder) add(LuiShelfKey(g.app,g.guest),g.display,L"Game");
            current = LuiBindingChoice(context,L"Edit Home pins",status,rows,current);
            if (current < 0) return;
            const auto key = keys[current];
            if (Toggle(key,games)) status = data.Pinned(key) ? L"Pinned to Home" : L"Removed from Home";
            else status = L"Could not save. Check storage or remove a pin first (25 maximum).";
        }
    }

    int Hit(const GhMetroFrame& f,float x,float y) const {
        for (int i=First(); i<int(Cards().size()) && i<First()+5; ++i)
            if (f.Card(i-First()).Contains(x,y)) return i;
        return -1;
    }
    void Populate(GhDashboardPageContext& data,const std::vector<LauncherItem>& games) const {
        data.onShelf = active;
        data.showingPins = favorites;
        data.shelfSelection = selected;
        data.shelfCount = int(Cards().size());
        for (int i=First(); i<data.shelfCount && i<First()+5; ++i) {
            const auto& card = Cards()[i];
            auto glyph = card.workshop ? GhMetroGlyph::Packages : GhMetroGlyph::Library;
            if (card.tool>=0) {
                switch (kLuiTools[card.tool].action) {
                case LuiTool::Display: case LuiTool::Sticks: case LuiTool::Bindings: glyph=GhMetroGlyph::Sliders; break;
                case LuiTool::Storage: case LuiTool::Backups: glyph=GhMetroGlyph::Installed; break;
                case LuiTool::History: case LuiTool::Travel: glyph=GhMetroGlyph::Diagnostics; break;
                case LuiTool::Updates: glyph=GhMetroGlyph::Packages; break;
                default: glyph=GhMetroGlyph::Settings; break;
                }
            }
            data.shelf[i-First()] = {card.label.c_str(),card.row<0 ? 0u : games[card.row].app,
                                     glyph,data.Pinned(card.key)};
        }
    }
};
