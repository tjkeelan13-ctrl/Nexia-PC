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
    void Load(const std::vector<LauncherItem>& games) {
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
            auto add = [&](const std::string& key,const std::wstring& text,const wchar_t* hint) {
                if (key.empty() || std::find(keys.begin(),keys.end(),key)!=keys.end()) return;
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
    void Draw(const GhMetroFrame& f,const std::vector<LauncherItem>& games) const {
        using namespace ghmetro;
        const float s=f.unit, fs=s*g_ghUi.textScale;
        if (s<=0) return;
        const auto area=Rect(f.shelf);
        const auto& cards=Cards();
        if (cards.empty()) {
            Panel(area,Color(GH_ROLE_PANEL),s);
            Text(favorites ? L"My pins   ·   Press A to choose games, tools or Workshop loadouts"
                           : L"Quick Play   ·   Your recent games will appear here",
                 Type::Tile,GhUiInset(area,18.f*s,0),Color(GH_ROLE_TEXT));
            if (active) Focus(area,s);
            return;
        }
        for (int i=First(); i<int(cards.size()) && i<First()+5; ++i) {
            const auto& card=cards[i];
            const auto r=Rect(f.Card(i-First()));
            const bool focused = active && selected==i;
            GhUiFocusPaint motion(ghuimotion::Part::Home,64+i,r,focused);
            Panel(r,Color(GH_ROLE_PANEL_ALT),s);
            const auto app = card.row<0 ? 0u : games[card.row].app;
            const bool art = app && (GhUiArtDraw(r,app,GH_ART_HERO,1.f,.45f) || GhUiArtDraw(r,app,GH_ART_COVER,1.f,.38f));
            const float height = (std::min)(GhUiH(r)*.48f,41.f*fs);
            if (!art) {
                auto icon=r; icon.bottom-=height;
                const float edge = (std::min)(GhUiH(icon)*.75f,60.f*s);
                GhMetroTileGlyph(GhUiCenterBox(icon,edge,edge),card.tool>=0 ? GhMetroGlyph::Settings :
                    card.workshop ? GhMetroGlyph::Packages : GhMetroGlyph::Library);
            }
            const auto label=D2D1::RectF(r.left,r.bottom-height,r.right,r.bottom);
            Fill(label,Color(focused ? GH_ROLE_SELECTION : GH_ROLE_PANEL),.94f);
            Text(card.label.c_str(),Type::Detail,GhUiInset(label,11.f*s,0),Color(focused ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT));
            if (!favorites && data.Pinned(card.key)) Fill(D2D1::RectF(r.left,r.top,r.left+60.f*s,r.top+6.f*s),Color(GH_ROLE_ACCENT));
            if (focused) Focus(r,s);
        }
        if (cards.size()>5) {
            const auto count=std::to_wstring(selected+1)+L" / "+std::to_wstring(cards.size());
            Text(count.c_str(),Type::Detail,Rect(f.footer),Color(GH_ROLE_TEXT_ON_BG),DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
    }
};
