// Home's navigation and rectangles are independent of Direct2D so controller
// focus, hit testing and rendering all use the same mosaic at every TV size.
#pragma once
#include "gh_ui_dashboard.h"
#include "gh_console_home.h"
#include <array>
#include <cmath>

enum class GhMetroHub { Home, System };
inline constexpr int GhMetroHubCount = 2;
inline constexpr int GhMetroNeighborDirection(GhMetroHub hub) {
    return hub == GhMetroHub::Home ? 1 : -1;
}

struct GhMetroTile {
    GhDashboardAction action{};
    int x{}, y{}, w{}, h{};
    bool feature{};
};

struct GhMetroBoard {
    std::array<GhMetroTile, 9> tiles{};
    int count = 0, rows = 3;
    void Add(GhDashboardAction a, int x, int y, int w, int h, bool large = false) {
        tiles[count++] = {a,x,y,w,h,large};
    }
    const GhMetroTile* At(int x, int y) const {
        for (int i = 0; i < count; ++i) {
            const auto& t = tiles[i];
            if (x >= t.x && x < t.x + t.w && y >= t.y && y < t.y + t.h) return &t;
        }
        return nullptr;
    }
};

inline GhMetroBoard GhMetroTiles(GhMetroHub hub, bool recent, bool diagnostics = true, bool store = true)
{
    using enum GhDashboardAction;
    GhMetroBoard b;
    if (hub == GhMetroHub::Home) {
        b.Add(Library, 0,0,3,2,true);
        b.Add(recent ? Recent : Available, 3,0,2,2,true);
        b.Add(Installed, 0,2,store ? 1 : 2,1);
        b.Add(Search, store ? 1 : 2,2,store || recent ? 1 : 3,1);
        if (store) b.Add(Store, 2,2,recent ? 1 : 3,1);
        if (recent) b.Add(Available, 3,2,2,1);
    } else {
#if defined(GH_NEXIA_CONSOLE_THEME) && defined(GH_PACKAGED_STEAM_LIBRARY)
        b.Add(Settings, 0,0,3,2);
        b.Add(Tools, 0,2,3,1);
#else
        b.Add(Settings, 0,0,3,3);
#endif
        b.Add(Updates, 3,0,2,1);
        b.Add(Manage, 3,1,2,diagnostics ? 1 : 2);
        if (diagnostics) b.Add(Diagnostics, 3,2,2,1);
    }
    return b;
}

class GhMetroMenu {
    struct Cell { int x{}, y{}; };
    GhMetroHub hub_ = GhMetroHub::Home;
    std::array<Cell,GhMetroHubCount> cells_{};
    bool diagnostics_, store_, recent_ = false, tabs_ = false;
    bool shelfVisible_ = false;
    unsigned revision_ = 0;
    int direction_ = 0;
    Cell& CellHere() { return cells_[int(hub_)]; }
    void Switch(GhMetroHub hub, int direction) {
        if (hub==hub_) return;
        hub_ = hub;
        direction_ = direction;
        ++revision_;
    }
public:
    explicit GhMetroMenu(bool diagnostics = true, bool store = true) : diagnostics_(diagnostics), store_(store) {}
    void SetRecent(bool available) {
        if (available == recent_) return;
        auto& home = cells_[int(GhMetroHub::Home)];
        const auto old = GhMetroTiles(GhMetroHub::Home,recent_,diagnostics_,store_);
        const auto action = old.At(home.x,home.y)->action;
        recent_ = available;
        const auto next = GhMetroTiles(GhMetroHub::Home,recent_,diagnostics_,store_);
        if (next.At(home.x,home.y)->action==action) return;
        for (int i=0;i<next.count;++i)
            if (next.tiles[i].action==action) { home={next.tiles[i].x,next.tiles[i].y}; return; }
        // A disappearing Last played feature falls back to Ready to install in place.
    }
    GhMetroHub Hub() const { return hub_; }
    void SetShelf(bool visible) { shelfVisible_ = visible; }
    bool Shelf() const { return shelfVisible_ && hub_ == GhMetroHub::Home; }
    bool OnBottomRow() const {
        if (tabs_) return false;
        const auto& c = cells_[int(hub_)];
        const auto board = Board();
        const auto* tile = board.At(c.x,c.y);
        return tile && tile->y+tile->h == board.rows;
    }
    bool OnTabs() const { return tabs_; }
    unsigned Revision() const { return revision_; }
    int SelectionDirection() const { return direction_; }
    GhMetroBoard Board() const { return GhMetroTiles(hub_,recent_,diagnostics_,store_); }
    GhDashboardAction Focus() const {
        if (tabs_) return GhDashboardAction::None;
        const auto cell=cells_[int(hub_)];
        const auto board=Board();
        return board.At(cell.x,cell.y)->action;
    }
    void SelectHub(GhMetroHub hub, bool tabs) {
        Switch(hub,int(hub)>int(hub_) ? 1 : -1);
        tabs_=tabs;
    }
    bool StepHub(int direction) {
        if (direction != GhMetroNeighborDirection(hub_)) return false;
        Switch(static_cast<GhMetroHub>(int(hub_)+direction), direction);
        return true;
    }
    void SelectTile(const GhMetroTile& tile, int column=0, int row=0) {
        CellHere()={tile.x+std::clamp(column,0,tile.w-1), tile.y+std::clamp(row,0,tile.h-1)};
        tabs_=false;
    }
    bool RestoreFocus(GhDashboardAction action) {
        for (const auto hub : {GhMetroHub::Home, GhMetroHub::System}) {
            const auto board = GhMetroTiles(hub,recent_,diagnostics_,store_);
            for (int i = 0; i < board.count; ++i) {
                if (board.tiles[i].action != action) continue;
                SelectHub(hub, false);
                SelectTile(board.tiles[i]);
                return true;
            }
        }
        return false;
    }
    GhDashboardAction Apply(uint8_t actions) {
        if (actions & ghinput::Back) {
            if (tabs_) tabs_ = false;
            else if (hub_ != GhMetroHub::Home) SelectHub(GhMetroHub::Home, false);
            return GhDashboardAction::None;
        }
        if (actions & (ghinput::PreviousTab | ghinput::NextTab)) {
            const int step = bool(actions & ghinput::NextTab) - bool(actions & ghinput::PreviousTab);
            if (step) StepHub(step);
            return GhDashboardAction::None;
        }
        if (actions & ghinput::Open) {
            if (!tabs_) return Focus();
            tabs_=false;
            return GhDashboardAction::None;
        }
        const int dx=bool(actions & ghinput::Right)-bool(actions & ghinput::Left);
        const int dy=dx ? 0 : bool(actions & ghinput::Down)-bool(actions & ghinput::Up);
        if (!dx && !dy) return GhDashboardAction::None;
        if (tabs_) {
            if (dx) StepHub(dx);
            if (dy>0) tabs_=false;
            return GhDashboardAction::None;
        }
        const auto board=Board();
        auto& cell=CellHere();
        const auto* current=board.At(cell.x,cell.y);
        int x=cell.x, y=cell.y;
        for (;;) {
            x+=dx; y+=dy;
            const auto* next=board.At(x,y);
            if (!next) {
                if (dx && StepHub(dx)) {
                    // Enter on the same row. At an outside edge the focus stays put.
                    CellHere()={dx>0 ? 0 : 4,y};
                } else if (y<0) tabs_=true;
                break;
            }
            if (next!=current) { cell={x,y}; break; }
        }
        return GhDashboardAction::None;
    }
};

struct GhMetroRect {
    float l{}, t{}, r{}, b{};
    bool Contains(float x,float y) const { return x >= l && x < r && y >= t && y < b; }
};

struct GhMetroFrame {
    GhMetroRect board{}, header{}, footer{}, brand{}, peek{}, clip{};
    int peekDirection = 1;
    bool atRest = true;
    std::array<GhMetroRect,GhMetroHubCount> tabs{};
    float gap{}, unit{};
    GhMetroRect shelf{};
    void ReserveShelf() {
        const auto height = board.b-board.t;
        shelf = {board.l, board.b-height*.19f, board.r, board.b+height*.048f};
        board.b = shelf.t-2.f*gap;
    }
    GhMetroRect Card(int i) const {
        const float step = (shelf.r-shelf.l+gap)/ghhome::CardsPerPage;
        return {shelf.l+i*step,shelf.t,shelf.l+(i+1)*step-gap,shelf.b};
    }
    float Stride() const { return board.r - board.l + 2.f*gap; }
    void Slide(float offset) {
        const float dx = offset*Stride();
        board.l += dx; board.r += dx;
        shelf.l += dx; shelf.r += dx;
        atRest = std::abs(dx) < 1.f;
    }
    GhMetroRect Tile(const GhMetroTile& tile) const {
        const float dx = (board.r - board.l + gap) / 5.f;
        const float dy = (board.b - board.t + gap) / 3.f;
        return {board.l + dx * tile.x, board.t + dy * tile.y,
                board.l + dx * (tile.x + tile.w) - gap,
                board.t + dy * (tile.y + tile.h) - gap};
    }
};

inline GhMetroFrame GhMetroArrange(const GhMetroRect& safe, float textScale, GhMetroHub hub)
{
    const float w = safe.r-safe.l, h = safe.b-safe.t;
    GhMetroFrame f{};
    f.unit = (std::min)(w / 1840.f, h / 1010.f);
    f.gap = 7.f * f.unit;
    const float left = safe.l + w*.072f, right = safe.r - w*.072f;
    f.board = {left,safe.t+h*.275f,right,safe.t+h*.814f};
    f.peekDirection = GhMetroNeighborDirection(hub);
    f.peek = f.peekDirection > 0 ? GhMetroRect{right+2.f*f.gap, f.board.t, safe.r, f.board.b}
                                 : GhMetroRect{safe.l, f.board.t, left-2.f*f.gap, f.board.b};
    f.clip = {safe.l, f.board.t-8.f*f.unit, safe.r, f.board.b+6.f*f.unit};
    f.header = {left,safe.t+h*.164f,right,f.board.t-14.f*f.unit};
    f.footer = {left,safe.t+h*.875f,right,safe.b-h*.04f};
    f.brand = {safe.l+w*.60f,safe.t+h*.027f,right,safe.t+h*.115f};
    float x = left;
    const float widths[] = {191,237};
    for (int i=0; i<GhMetroHubCount; ++i) {
        const float width = widths[i] * f.unit * textScale;
        f.tabs[i] = {x,f.header.t,x+width,f.header.b};
        x += width + 6.f * f.unit;
    }
    return f;
}

struct GhMetroHit {
    enum Kind { None, Tab, Peek, Tile } kind = None;
    int index = 0;
    bool operator==(const GhMetroHit&) const = default;
};

inline GhMetroHit GhMetroTarget(const GhMetroMenu& menu, const GhMetroFrame& frame, float x, float y)
{
    for (int i=0; i<GhMetroHubCount; ++i)
        if (frame.tabs[i].Contains(x,y)) return {GhMetroHit::Tab,i};
    if (!frame.clip.Contains(x,y)) return {};
    if (frame.atRest && frame.peek.Contains(x,y)) return {GhMetroHit::Peek,frame.peekDirection};
    const auto board=menu.Board();
    for (int i=0; i<board.count; ++i)
        if (frame.Tile(board.tiles[i]).Contains(x,y)) return {GhMetroHit::Tile,i};
    // A narrow halo fits inside half the gutter. Corners and gutter midpoints stay empty.
    const float reach=.40f*frame.gap;
    for (int i=0; i<board.count; ++i) {
        const auto r=frame.Tile(board.tiles[i]);
        const bool withinX=x>=r.l && x<r.r, withinY=y>=r.t && y<r.b;
        if ((withinX && y>=r.t-reach && y<r.b+reach) ||
            (withinY && x>=r.l-reach && x<r.r+reach)) return {GhMetroHit::Tile,i};
    }
    return {};
}

inline GhDashboardAction GhMetroClick(GhMetroMenu& menu, const GhMetroFrame& frame, float x, float y)
{
    const auto hit=GhMetroTarget(menu,frame,x,y);
    if (hit.kind==GhMetroHit::Tab) menu.SelectHub(static_cast<GhMetroHub>(hit.index),false);
    else if (hit.kind==GhMetroHit::Peek) menu.StepHub(hit.index);
    else if (hit.kind==GhMetroHit::Tile) {
        const auto tile=menu.Board().tiles[hit.index];
        const auto r=frame.Tile(tile);
        const float cw=(r.r-r.l+frame.gap)/tile.w, ch=(r.b-r.t+frame.gap)/tile.h;
        // Follow a click in the lower half of a large tile from that row on the next D-pad move.
        menu.SelectTile(tile,int((x-r.l)/cw),int((y-r.t)/ch));
        return tile.action;
    }
    return GhDashboardAction::None;
}

class GhMetroHover {
    float x_=-1, y_=-1;
    bool seen_=false;
    GhMetroHit hit_{};
public:
    void Reset() { seen_=false; }
    bool Moved(float x, float y, GhMetroHit hit) {
        const bool changed=seen_ && (x!=x_ || y!=y_) && hit.kind!=GhMetroHit::None && hit!=hit_;
        x_=x; y_=y; hit_=hit; seen_=true;
        return changed;
    }
};
