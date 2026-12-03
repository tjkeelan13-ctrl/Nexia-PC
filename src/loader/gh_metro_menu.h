// Home's navigation and rectangles are independent of Direct2D so controller
// focus, hit testing and rendering all use the same mosaic at every TV size.
#pragma once
#include "gh_ui_dashboard.h"
#include <array>

enum class GhMetroHub { Home, Games, System };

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

inline GhMetroBoard GhMetroTiles(GhMetroHub hub, bool recent, bool diagnostics)
{
    using enum GhDashboardAction;
    GhMetroBoard b;
    if (hub == GhMetroHub::Home) {
        b.Add(Search, 0,0,1,1);
        b.Add(Manage, 0,1,1,1);
        b.Add(Library, 1,0,2,2,true);
        b.Add(recent ? Recent : Available, 3,0,2,2,true);
        b.Add(Installed, 0,2,recent ? 1 : 2,1);
        if (recent) b.Add(Available, 1,2,1,1);
        b.Add(Packages, 2,2,1,1);
        b.Add(Themes, 3,2,diagnostics ? 1 : 2,1);
        if (diagnostics) b.Add(Diagnostics, 4,2,1,1);
    } else if (hub == GhMetroHub::Games) {
        b.Add(Library, 0,0,3,2,true);
        b.Add(recent ? Recent : Available, 3,0,2,2,true);
        b.Add(Installed, 0,2,2,1);
        b.Add(Search, 2,2,recent ? 1 : 3,1);
        if (recent) b.Add(Available, 3,2,2,1);
    } else {
        b.rows = 2;
        b.Add(Packages, 0,0,2,2);
        b.Add(Themes, 2,0,1,2);
        b.Add(Manage, 3,0,2,diagnostics ? 1 : 2);
        if (diagnostics) b.Add(Diagnostics, 3,1,2,1);
    }
    return b;
}

class GhMetroMenu {
    GhMetroHub hub_ = GhMetroHub::Home;
    int x_ = 1, y_ = 0;
    bool recent_ = false, diagnostics_ = true, tabs_ = false;
public:
    explicit GhMetroMenu(bool diagnostics) : diagnostics_(diagnostics) {}
    void SetRecent(bool available) { recent_ = available; }
    GhMetroHub Hub() const { return hub_; }
    bool OnTabs() const { return tabs_; }
    GhMetroBoard Board() const { return GhMetroTiles(hub_, recent_, diagnostics_); }
    GhDashboardAction Focus() const {
        const auto b = Board();
        const auto* t = b.At(x_, y_);
        return t && !tabs_ ? t->action : GhDashboardAction::None;
    }
    void SelectHub(GhMetroHub hub, bool tabs) {
        hub_ = hub;
        tabs_ = tabs;
        x_ = hub == GhMetroHub::Home ? 1 : 0;
        y_ = 0;
    }
    void StepHub(int direction) {
        SelectHub(static_cast<GhMetroHub>((int(hub_) + direction + 3) % 3), tabs_);
    }
    void SelectTile(const GhMetroTile& t) { x_ = t.x; y_ = t.y; tabs_ = false; }
    GhDashboardAction Apply(uint8_t actions) {
        if (actions & ghinput::Back) {
            if (hub_ == GhMetroHub::Home) return GhDashboardAction::Library;
            SelectHub(GhMetroHub::Home, false);
            return GhDashboardAction::None;
        }
        if (actions & ghinput::Open) {
            if (!tabs_) return Focus();
            tabs_ = false;
            return GhDashboardAction::None;
        }
        const int dx = bool(actions & ghinput::Right) - bool(actions & ghinput::Left);
        const int dy = dx ? 0 : bool(actions & ghinput::Down) - bool(actions & ghinput::Up);
        if (!dx && !dy) return GhDashboardAction::None;
        if (tabs_) {
            if (dx) StepHub(dx);
            if (dy > 0) tabs_ = false;
            return GhDashboardAction::None;
        }
        const auto b = Board();
        const auto* here = b.At(x_, y_);
        // Remember the entry column/row inside a spanning tile, so moving
        // straight down and back up preserves the player's spatial position.
        int x = x_, y = y_;
        while (true) {
            x += dx; y += dy;
            const auto* next = b.At(x, y);
            if (!next) {
                if (y < 0) tabs_ = true;
                break;
            }
            if (next != here) { x_ = x; y_ = y; break; }
        }
        return GhDashboardAction::None;
    }
};

struct GhMetroRect {
    float l{}, t{}, r{}, b{};
    bool Contains(float x,float y) const { return x >= l && x < r && y >= t && y < b; }
};

struct GhMetroFrame {
    GhMetroRect board{}, header{}, footer{}, brand{};
    std::array<GhMetroRect,3> tabs{};
    float gap{}, unit{};
    GhMetroRect Tile(const GhMetroTile& tile) const {
        const float dx = (board.r - board.l + gap) / 5.f;
        const float dy = (board.b - board.t + gap) / 3.f;
        return {board.l + dx * tile.x, board.t + dy * tile.y,
                board.l + dx * (tile.x + tile.w) - gap,
                board.t + dy * (tile.y + tile.h) - gap};
    }
};

inline GhMetroFrame GhMetroArrange(const GhMetroRect& safe, float textScale)
{
    const float w = safe.r-safe.l, h = safe.b-safe.t;
    GhMetroFrame f{};
    f.unit = (std::min)(w / 1840.f, h / 1010.f);
    f.gap = 7.f * f.unit;
    const float left = safe.l + w*.072f, right = safe.r - w*.072f;
    f.board = {left,safe.t+h*.275f,right,safe.t+h*.814f};
    f.header = {left,safe.t+h*.164f,right,f.board.t-14.f*f.unit};
    f.footer = {left,safe.t+h*.875f,right,safe.b-h*.04f};
    f.brand = {safe.l+w*.60f,safe.t+h*.027f,right,safe.t+h*.115f};
    float x = left;
    const float widths[] = {191,209,237};
    for (int i=0; i<3; ++i) {
        const float width = widths[i] * f.unit * textScale;
        f.tabs[i] = {x,f.header.t,x+width,f.header.b};
        x += width + 6.f * f.unit;
    }
    return f;
}

inline GhDashboardAction GhMetroClick(GhMetroMenu& menu, const GhMetroFrame& frame, float x, float y)
{
    for (int i = 0; i < 3; ++i) {
        if (frame.tabs[i].Contains(x, y)) {
            menu.SelectHub(static_cast<GhMetroHub>(i), false);
            return GhDashboardAction::None;
        }
    }
    const auto board = menu.Board();
    for (int i = 0; i < board.count; ++i) {
        if (frame.Tile(board.tiles[i]).Contains(x, y)) {
            menu.SelectTile(board.tiles[i]);
            return menu.Focus();
        }
    }
    // A narrow halo fits inside half the tile gutter. Corners stay empty,
    // so a point between two diagonal tiles never activates a neighbour.
    const float reach = 0.40f * frame.gap;
    for (int i=0; i<board.count; ++i) {
        const auto r = frame.Tile(board.tiles[i]);
        const bool alongX = x >= r.l && x < r.r;
        const bool alongY = y >= r.t && y < r.b;
        if ((alongX && y >= r.t-reach && y < r.b+reach) ||
            (alongY && x >= r.l-reach && x < r.r+reach)) {
            menu.SelectTile(board.tiles[i]);
            return menu.Focus();
        }
    }
    return GhDashboardAction::None;
}
