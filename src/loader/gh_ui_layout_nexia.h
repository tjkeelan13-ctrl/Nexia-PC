// Nexia console layout for the native launcher and preview host.
#pragma once

#include "gh_ui_layout.h"
#include "gh_ui_layout_cabinet.h"
#include "gh_ui_layout_list.h"
#include "gh_ui_nexia_metrics.h"

namespace ghlayout_nexia {

inline float S() { return g_ghUi.textScale; }

inline D2D1_RECT_F Frame()
{
    const float margin = (std::min)(24.f * S(), g_ghUi.canvasH * 0.04f);
    return GhUiInset(GhUiFrame(), 0.f, margin);
}

inline void Rule(float left, float right, float y, int role = GH_ROLE_EDGE)
{
    GhUiFill(D2D1::RectF(left, y, right, y + GhThemeCurrent().stroke), role, 0.f);
}

// Group the controller hints into as many whole lines as the safe area needs.
// The chrome returns the remaining body after reservation, so progress and
// scrollable pages cannot paint underneath a wrapped footer.
inline void Footer(D2D1_RECT_F& frame, const GhUiHint* hints, int count,
                   const wchar_t* text = L"", const wchar_t* counter = L"")
{
    if (count == 0 && !*text && !*counter) return;
    const float s = S();
    const float pad = 18.f * s;
    const float lineH = (std::max)(44.f * s, GhUiLineHeight(GH_TYPE_SMALL) + 8.f * s);
    const float counterW = *counter ? GhUiMeasure(counter, GH_TYPE_SMALL) + 22.f * s : 0.f;
    const float hintW = (std::max)(100.f, GhUiW(frame) - pad * 2.f - counterW);
    int ends[8] = {};
    int lines = 0;
    for (int i = 0; i < count;) {
        int next = i + 1;
        while (next < count && GhUiHintsWidth(hints + i, next - i + 1) <= hintW)
            ++next;
        ends[lines++] = next;
        i = next;
    }
    if (lines == 0) lines = 1;
    const auto footer = GhUiCutBottom(frame, lineH * (float)lines + 12.f * s);
    frame.bottom -= 16.f * s;
    GhUiFill(footer, GH_ROLE_PANEL, 0.f);
    Rule(footer.left, footer.right, footer.top);
    float y = footer.top + 6.f * s;
    int first = 0;
    for (int row = 0; row < lines; ++row, y += lineH) {
        const auto band = D2D1::RectF(footer.left + pad, y, footer.right - pad - counterW, y + lineH);
        if (count > 0) GhUiHintBar(hints + first, ends[row] - first, band);
        else GhUiTextDraw(text, GH_TYPE_SMALL, band, GH_ROLE_TEXT_DIM_ON_BG);
        first = ends[row];
    }
    if (*counter)
        GhUiTextDraw(counter, GH_TYPE_SMALL,
                     D2D1::RectF(footer.right - pad - counterW, footer.top,
                                 footer.right - pad, footer.top + lineH + 12.f * s),
                     GH_ROLE_TEXT_ON_BG, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

inline void Header(D2D1_RECT_F& frame, const GhUiChrome& c)
{
    if (c.title.empty() && c.status.empty() && !c.actionCount && !c.badgeCount) return;
    const float s = S();
    const float pad = 22.f * s;
    const bool metadata = !c.status.empty() || c.actionCount || c.badgeCount;
    const float titleH = c.title.empty() ? 0.f : GhUiLineHeight(GH_TYPE_TITLE) + 18.f * s;
    const float metaH = metadata ? (std::max)(42.f * s, GhUiLineHeight(GH_TYPE_SMALL)) : 0.f;
    // At large type on a short display an entire second header row can
    // consume the space needed for a readable cover. Share a line whenever
    // the measured title, status and controls fit without clipping.
    const wchar_t* heading = c.title.c_str();
    if (c.search && std::wstring_view(heading) == L"NEXIA PC") heading = L"My games";
    else if (std::wstring_view(heading) == L"UPDATES") heading = L"Updates";
    const float titleW = GhUiMeasure(heading, GH_TYPE_TITLE);
    float metaW = GhUiMeasure(c.status.c_str(), GH_TYPE_SMALL) + (c.showDot() ? 20.f * s : 0.f);
    if (c.actionCount) metaW += GhUiHintsWidth(c.actions, c.actionCount) + pad;
    for (int i = 0; i < c.badgeCount; ++i)
        metaW += GhUiMeasure(c.badges[i].label.c_str(), GH_TYPE_KEY) + 34.f * s;
    const bool single = metadata && titleH && g_ghUi.canvasH / s < 860.f &&
                        titleW + metaW + 4.f * pad <= GhUiW(frame);
    const auto head = GhUiCutTop(frame, (single ? (std::max)(titleH, metaH) : titleH + metaH) + 8.f * s);
    GhUiFill(head, GH_ROLE_PANEL, 0.f);
    // The slim focus-blue rail leaves the title and status on a single quiet
    // surface, including when the larger text setting needs a second line.
    GhUiFill(D2D1::RectF(head.left,head.top,head.left+4.f*s,head.bottom),GH_ROLE_ACCENT,0);
    GhUiSteelFins(D2D1::RectF(head.right - GhUiW(head) * .25f, head.top,
                              head.right, head.top + titleH), s);
    Rule(head.left, head.right, head.bottom);
    if (!c.title.empty()) {
        const auto title = D2D1::RectF(head.left + pad, head.top + 2.f * s,
                                      head.right - pad, head.top + titleH);
        GhUiTextDraw(heading, GH_TYPE_TITLE, title, c.titleRole);
    }
    if (metadata) {
        const float top = single ? head.top : head.top + titleH;
        const float bottom = single ? head.bottom : top + metaH;
        const float cy = (top + bottom) * 0.5f;
        float right = head.right - pad;
        if (c.actionCount) {
            const float w = GhUiHintsWidth(c.actions, c.actionCount);
            GhUiHintBar(c.actions, c.actionCount,
                        D2D1::RectF((std::max)(head.left + pad, right - w), top, right, bottom),
                        DWRITE_TEXT_ALIGNMENT_TRAILING);
            right -= w + pad;
        }
        for (int i = c.badgeCount - 1; i >= 0; --i) {
            if (c.badges[i].label.empty()) continue;
            const float w = GhUiMeasure(c.badges[i].label.c_str(), GH_TYPE_KEY) + 24.f * s;
            if (right - w < head.left + pad) break;
            right -= w;
            GhUiBadgeDraw(c.badges[i], right, cy);
            right -= 10.f * s;
        }
        float x = head.left + pad + (single ? titleW + pad : 0.f);
        if (c.showDot() && x + 24.f * s < right) {
            GhUiDot(x + 5.f * s, cy, 5.f * s, c.statusRole);
            x += 20.f * s;
        }
        if (!c.status.empty() && x < right)
            GhUiTextDraw(c.status.c_str(), GH_TYPE_SMALL, D2D1::RectF(x, top, right, bottom), c.statusRole);
    }
    frame.top += 14.f * s;
}

inline void CommandBand(D2D1_RECT_F& frame, const GhUiChrome& c)
{
    if (!c.search && c.subline.empty() && c.note.empty()) return;
    const float s = S();
    const auto band = GhUiCutTop(frame, (std::max)(44.f * s, GhUiLineHeight(GH_TYPE_SMALL) + 8.f * s));
    float right = band.right;
    if (c.search) {
        const float w = (std::min)(GhUiW(band) * 0.42f, 470.f * s);
        const auto box = D2D1::RectF(right - w, band.top, right, band.bottom);
        GhUiFocusPaint motion(ghuimotion::Part::Search, 0, box, c.searchActive);
        GhUiFill(box, GH_ROLE_PANEL, 0.f);
        GhUiStroke(GhUiInset(box, 0.5f, 0.5f), c.searchActive ? GH_ROLE_ACCENT : GH_ROLE_EDGE,
                   0.f, GhThemeCurrent().stroke);
        const bool typed = c.searchActive || !c.searchLine.empty();
        const std::wstring query = typed ? std::wstring(c.searchLine.c_str()) + L"_" : L"Search";
        GhUiTextDraw(query.c_str(), GH_TYPE_SMALL, GhUiInset(box, 12.f * s, 0.f),
                     typed ? GH_ROLE_TEXT : GH_ROLE_TEXT_DIM);
        right -= w + 14.f * s;
    }
    if (!c.note.empty() && right > band.left + 40.f * s) {
        const float w = c.subline.empty() ? right - band.left : (right - band.left) * 0.54f;
        GhUiTextDraw(c.note.c_str(), GH_TYPE_SMALL, D2D1::RectF(right - w, band.top, right, band.bottom),
                     c.noteRole, DWRITE_TEXT_ALIGNMENT_TRAILING);
        right -= w + 12.f * s;
    }
    if (!c.subline.empty() && right > band.left)
        GhUiTextDraw(c.subline.c_str(), GH_TYPE_SMALL, D2D1::RectF(band.left, band.top, right, band.bottom),
                     GH_ROLE_TEXT_DIM_ON_BG);
    frame.top += 16.f * s;
}

inline void Tabs(D2D1_RECT_F& body, const GhUiChrome& c)
{
    if (!c.tabCount) return;
    const float s = S();
    float labelW = 0.f;
    for (int i = 0; i < c.tabCount; ++i)
        labelW = (std::max)(labelW, GhUiMeasure(c.tabs[i].c_str(), GH_TYPE_SMALL)
                                + GhUiMeasure(c.tabRight[i].c_str(), GH_TYPE_SMALL) + 56.f * s);
    const float width = (std::min)(GhUiW(body) * 0.34f, labelW);
    const float labelH = (std::min)(56.f * s, GhUiH(body) / (float)c.tabCount - 5.f * s);
    if (labelH < GhUiLineHeight(GH_TYPE_SMALL)) return;
    const float railH = (labelH + 5.f * s) * c.tabCount - 5.f * s;
    const auto rail = D2D1::RectF(body.left, body.top, body.left + width, body.top + railH);
    GhUiFill(rail, GH_ROLE_PANEL, 0.f);
    float y = rail.top;
    for (int i = 0; i < c.tabCount; ++i, y += labelH + 5.f * s) {
        const bool active = i == c.tab;
        const auto blade = D2D1::RectF(rail.left, y, rail.right, y + labelH);
        GhUiFocusPaint motion(ghuimotion::Part::Tab, i, blade, active && c.tabFocus);
        if (active) {
            GhUiTaperedFill(blade, GH_ROLE_SELECTION, 23.f * s);
            GhUiBladeFocus(blade, c.tabFocus ? GH_ROLE_ACCENT : GH_ROLE_EDGE);
        }
        float right = blade.right - 20.f * s;
        if (!c.tabRight[i].empty()) {
            const float w = GhUiMeasure(c.tabRight[i].c_str(), GH_TYPE_SMALL) + 8.f * s;
            GhUiTextDraw(c.tabRight[i].c_str(), GH_TYPE_SMALL,
                         D2D1::RectF(right - w, y, right, blade.bottom),
                         active ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT_DIM, DWRITE_TEXT_ALIGNMENT_TRAILING);
            right -= w + 8.f * s;
        }
        if (right > blade.left + 20.f * s)
            GhUiTextDraw(c.tabs[i].c_str(), GH_TYPE_SMALL,
                         D2D1::RectF(blade.left + 20.f * s, y, right, blade.bottom),
                         active ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT_DIM);
    }
    body.left = rail.right + 22.f * s;
}

inline D2D1_RECT_F Chrome(const GhUiChrome& c)
{
    auto frame = Frame();
    Footer(frame, c.hints, c.hintCount, c.footer.c_str(), c.counter.c_str());
    Header(frame, c);
    CommandBand(frame, c);
    Tabs(frame, c);
    return frame;
}

inline int g_wallColumns = 1;
inline int Cols(const GhUiListVM&) { return g_wallColumns; }

inline void Grid(const GhUiListVM& vm, const D2D1_RECT_F& body)
{
    const float s = S();
    const auto field = GhUiInset(body, 6.f * s, 6.f * s);
    const auto wall = ghnexiaui::Wall(GhUiW(field), GhUiH(field), s, vm.gridCols, vm.count);
    g_wallColumns = wall.columns;
    if (vm.count <= 0) {
        ghlayout_list::List(vm, field);
        return;
    }
    if (wall.coverH <= 0.f) return;
    const int rows = (vm.count + wall.columns - 1) / wall.columns;
    const int first = GhUiScrollTop(vm.sel >= 0 ? vm.sel / wall.columns : 0, rows, wall.rows);
    GhUiRow item;
    for (int row = first; row < rows && row < first + wall.rows; ++row) {
        for (int col = 0; col < wall.columns; ++col) {
            const int i = row * wall.columns + col;
            if (i >= vm.count) break;
            vm.getRow(i, item);
            const float x = field.left + wall.stepX * (float)col;
            const float y = field.top + (wall.coverH + wall.gap) * (float)(row - first);
            const auto tile = D2D1::RectF(x, y, x + wall.coverW, y + wall.coverH);
            const unsigned key = item.appId ? item.appId : (0x80000000u | unsigned(i));
            GhUiFocusPaint motion(ghuimotion::Part::Cover, key, tile, i == vm.sel, !item.disabled && !item.header);
            ghlayout_cabinet::Poster(tile, item, i == vm.sel);
            if (i == vm.sel)
                GhUiTaperedFill(D2D1::RectF(tile.left - 3.f * s, tile.top - 3.f * s,
                                          tile.left + wall.coverW * 0.42f, tile.top + 5.f * s),
                               GH_ROLE_ACCENT, 7.f * s);
        }
    }
    if (wall.rows == 1 && vm.sel >= 0 && vm.sel < vm.count) {
        const float top = field.top + wall.coverH + wall.gap;
        const float nameH = GhUiLineHeight(GH_TYPE_ITEM);
        const float detailH = GhUiLineHeight(GH_TYPE_SMALL);
        if (field.bottom - top >= nameH + detailH + 12.f * s) {
            vm.getRow(vm.sel, item);
            const auto caption = D2D1::RectF(field.left, top, field.right, top + nameH + detailH + 12.f * s);
            GhUiFill(caption, GH_ROLE_PANEL, 0.f);
            GhUiBladeFocus(caption);
            auto text = GhUiInset(caption, 22.f * s, 6.f * s);
            GhUiTextDraw(item.title.c_str(), GH_TYPE_ITEM, GhUiCutTop(text, nameH), GH_ROLE_TEXT);
            const auto meta = GhUiCutTop(text, detailH);
            std::wstring status = item.right.c_str();
            if (item.hasBadge && !item.badge.label.empty()) {
                if (!status.empty()) status += L"  ·  ";
                status += item.badge.label.c_str();
            }
            GhUiTextDraw(status.c_str(), GH_TYPE_SMALL, meta, GH_ROLE_TEXT_DIM);
        }
    }

    // Keep the existing asynchronous cover provider warm for the next scroll.
    const int warmRows[] = {first - 1, first + wall.rows};
    for (int row : warmRows) {
        if (row < 0 || row >= rows) continue;
        for (int col = 0; col < wall.columns; ++col) {
            const int i = row * wall.columns + col;
            if (i >= vm.count) break;
            vm.getRow(i, item);
            GhUiArtWarm(item.appId, GH_ART_COVER);
        }
    }
}

inline void Progress(const GhUiProgressVM& vm, const D2D1_RECT_F& body)
{
    auto card = body;
    card.right = (std::min)(card.right, card.left + 1380.f * S());
    GhUiTransferProgress(vm, card, false, true);
}

inline void Message(const GhUiMessageVM& vm, const D2D1_RECT_F& body)
{
    const float s = S();
    const float pad = 20.f * s;
    const float gap = 10.f * s;
    const float width = (std::min)(GhUiW(body), 1240.f * s);
    const float innerW = width - 2.f * pad;
    if (innerW <= 0.f || GhUiH(body) <= 2.f * pad) return;
    const bool steps = vm.stepCount > 0;
    wchar_t step[32] = {};
    if (steps) swprintf(step, 32, L"%d / %d", vm.stepIndex + 1, vm.stepCount);
    const float stepW = steps ? GhUiMeasure(step, GH_TYPE_SMALL) + gap : 0.f;
    const bool separateStep = steps && (vm.heading.empty() ||
        GhUiMeasure(vm.heading.c_str(), GH_TYPE_TITLE) + stepW >= innerW);
    const float stepH = separateStep ? GhUiLineHeight(GH_TYPE_SMALL) + gap : 0.f;
    int headingType = GH_TYPE_TITLE;
    float headingH = vm.heading.empty() ? 0.f : GhUiLineHeight(headingType) + gap;
    const float logH = vm.hasLog && !vm.log.empty() && innerW > 2.f * pad
        ? GhUiParagraphHeight(vm.log.c_str(), GH_TYPE_LOG, innerW - 2.f * pad) + 2.f * gap : 0.f;
    const float fixedH = 2.f * pad + stepH + (logH ? gap + logH : 0.f);
    int proseType = GH_TYPE_ITEM;
    float proseH = GhUiParagraphHeight(vm.body.c_str(), proseType, innerW);
    if (fixedH + headingH + proseH > GhUiH(body)) {
        headingType = GH_TYPE_ITEM;
        headingH = vm.heading.empty() ? 0.f : GhUiLineHeight(headingType) + gap;
        proseType = GH_TYPE_SMALL;
        proseH = GhUiParagraphHeight(vm.body.c_str(), proseType, innerW);
    }
    if (fixedH + headingH + proseH > GhUiH(body) && !vm.body.empty()) {
        proseType = GH_TYPE_LOG;
        proseH = GhUiParagraphHeight(vm.body.c_str(), proseType, innerW);
    }
    const float height = (std::min)(GhUiH(body), fixedH + headingH + proseH);
    const auto card = vm.centered ? GhUiCenterBox(body, width, height)
                                 : D2D1::RectF(body.left, body.top, body.left + width, body.top + height);
    GhUiPanel(card);
    GhUiSteelFins(D2D1::RectF(card.right - width * .24f, card.top, card.right, card.top + pad), s);
    const auto align = vm.centered ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING;
    auto inner = GhUiInset(card, pad, pad);
    const auto take = [&](float h) { return GhUiCutTop(inner, (std::min)(h, GhUiH(inner))); };
    if (separateStep)
        GhUiTextDraw(step, GH_TYPE_SMALL, take(stepH), GH_ROLE_TEXT_DIM, align);
    if (headingH) {
        auto band = take(headingH);
        if (steps && !separateStep) {
            GhUiTextDraw(step, GH_TYPE_SMALL, band, GH_ROLE_TEXT_DIM, DWRITE_TEXT_ALIGNMENT_TRAILING);
            band.right -= stepW;
        }
        GhUiTextDraw(vm.heading.c_str(), headingType, band, GH_ROLE_TEXT, align);
    }
    if (proseH && GhUiH(inner) > 0.f)
        GhUiParagraph(vm.body.c_str(), proseType, take(proseH), vm.bodyRole, align);
    if (logH && GhUiH(inner) > 3.f * gap) {
        inner.top += gap;
        GhUiPanel(inner, GH_ROLE_PANEL_ALT);
        GhUiParagraph(vm.log.c_str(), GH_TYPE_LOG, GhUiInset(inner, pad, gap), GH_ROLE_TEXT_DIM);
    }
}

inline void Qr(const GhUiQrVM& vm, const D2D1_RECT_F& body)
{
    const float s = S();
    const float linesH = (vm.heading.empty() ? 0.f : 68.f) + (vm.caption.empty() ? 0.f : 46.f)
                       + (vm.sub.empty() ? 0.f : 36.f) + (vm.status.empty() ? 0.f : 36.f);
    const float codeSize = vm.modules && vm.size > 0 ? 420.f * s : 0.f;
    const float height = (std::min)(GhUiH(body), (linesH + 48.f) * s + codeSize);
    const auto card = GhUiCenterBox(body, (std::min)(GhUiW(body), 1100.f * s), height);
    GhUiPanel(card);
    GhUiSteelFins(D2D1::RectF(card.right - GhUiW(card) * .24f, card.top, card.right,
                              card.top + 16.f * s), s);
    ghlayout_list::Qr(vm, GhUiInset(card, 20.f * s, 16.f * s));
}

inline void TitlePage(const GhUiModalVM& vm)
{
    const float s = S();
    auto frame = Frame();
    Footer(frame, vm.hints, vm.hintCount);
    if (GhUiW(frame) <= 0.f || GhUiH(frame) <= 0.f) return;
    GhUiPanel(frame);

    auto details = frame;
    const auto hero = GhUiCutTop(details, GhUiH(frame) * 0.43f);
    GhUiFill(hero, GH_ROLE_PANEL_ALT, 0.f);
    const bool art = GhUiArtDraw(hero, vm.appId, GH_ART_HERO, 1.f, 0.28f);
    if (art) GhUiScrimUp(hero, 0.88f);
    else
        GhUiTaperedFill(D2D1::RectF(hero.left, hero.top, hero.left + GhUiW(hero) * 0.58f, hero.bottom),
                       GH_ROLE_SELECTION, 48.f * s);
    Rule(hero.left, hero.right, hero.bottom);

    const float pad = 22.f * s;
    const float coverW = (std::min)(GhUiW(frame) * 0.21f, (GhUiH(frame) - pad * 2.f) * 0.47f);
    const auto cover = D2D1::RectF(frame.left + pad, frame.top + pad,
                                  frame.left + pad + coverW, frame.top + pad + coverW * 1.5f);
    GhUiFill(cover, GH_ROLE_PANEL_ALT, 0.f);
    if (!GhUiArtDraw(cover, vm.appId, GH_ART_COVER, 1.f, 0.4f))
        ghlayout_cabinet::Plate(cover, vm.heading.c_str(), false);
    GhUiStroke(GhUiInset(cover, 0.5f, 0.5f), GH_ROLE_EDGE, 0.f, GhThemeCurrent().stroke);

    const float left = cover.right + 28.f * s;
    const float right = hero.right - pad;
    const auto name = D2D1::RectF(left, hero.top + 10.f * s, right, hero.bottom - 18.f * s);
    GhUiTextDraw(vm.heading.c_str(), GH_TYPE_TITLE, name, GH_ROLE_WHITE,
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_FAR);

    auto text = D2D1::RectF(left, details.top + 16.f * s, right, details.bottom - pad);
    const bool actionable = vm.choiceCount > 0 && !vm.choices[vm.sel].empty();
    D2D1_RECT_F play = {};
    if (actionable) {
        play = GhUiCutBottom(text, (std::max)(60.f * s, GhUiLineHeight(GH_TYPE_ITEM)));
        play.right = (std::min)(play.right, play.left + 382.f * s);
        text.bottom -= 8.f * s;
    }
    if (vm.hasChip && !vm.chip.label.empty()) {
        const float height = GhUiLineHeight(GH_TYPE_KEY) + 8.f * s;
        GhUiBadgeDraw(vm.chip, text.left, text.top + height * 0.5f);
        text.top += height + 12.f * s;
    }
    if (!vm.detail.empty())
        GhUiTextDraw(vm.detail.c_str(), GH_TYPE_ITEM,
                     GhUiCutTop(text, GhUiLineHeight(GH_TYPE_ITEM)), GH_ROLE_TEXT);
    if (!vm.note.empty() && GhUiH(text) > GhUiLineHeight(GH_TYPE_SMALL)) {
        text.top += 8.f * s;
        GhUiParagraph(vm.note.c_str(), GH_TYPE_SMALL, text, GH_ROLE_TEXT_DIM);
    }
    if (actionable) {
        GhUiFocusPaint motion(ghuimotion::Part::Choice, 0, play, true);
        GhUiTaperedFill(play, GH_ROLE_ACCENT, 20.f * s);
        float x = play.left + 18.f * s;
        x += GhUiGlyphDraw(GH_GLYPH_A, x, (play.top + play.bottom) * 0.5f, GH_ROLE_BG) + 12.f * s;
        GhUiTextDraw(vm.choices[vm.sel].c_str(), GH_TYPE_ITEM,
                     D2D1::RectF(x, play.top, play.right - 20.f * s, play.bottom), GH_ROLE_BG);
    }
}

inline void Modal(const GhUiModalVM& vm)
{
    if (vm.titlePage) {
        TitlePage(vm);
        return;
    }
    const float s = S();
    const auto frame = Frame();
    const float pad = 24.f * s;
    const float width = (std::min)(980.f * s, GhUiW(frame));
    const float headH = vm.heading.empty() ? 0.f : GhUiLineHeight(GH_TYPE_TITLE) + 10.f * s;
    const float innerW = width - 2.f * pad - 8.f * s;
    const float bodyH = vm.body.empty() ? 0.f : GhUiParagraphHeight(vm.body.c_str(), GH_TYPE_ITEM, innerW) + 10.f * s;
    const float detailH = vm.detail.empty() ? 0.f : GhUiLineHeight(GH_TYPE_ITEM) + 8.f * s;
    const float noteH = vm.note.empty() ? 0.f : GhUiParagraphHeight(vm.note.c_str(), GH_TYPE_SMALL, innerW) + 10.f * s;
    const float buttonH = vm.choiceCount ? GhUiLineHeight(GH_TYPE_SMALL) + 18.f * s : 0.f;
    const float hintH = vm.hintCount ? GhUiLineHeight(GH_TYPE_SMALL) + 18.f * s : 0.f;
    const float height = (std::min)(GhUiH(frame), headH + bodyH + detailH + noteH + buttonH + hintH + 2.f * pad);
    const int accent = vm.danger ? GH_ROLE_WARN : GH_ROLE_ACCENT;
    const auto box = GhUiCenterBox(frame, width, height);
    GhUiTaperedFill(box, GH_ROLE_PANEL, 24.f * s);
    GhUiBladeFocus(box, accent);
    auto inner = GhUiInset(box, pad, pad);
    inner.left += 8.f * s;
    const auto footer = GhUiCutBottom(inner, hintH);
    const auto choices = GhUiCutBottom(inner, buttonH);
    if (headH)
        GhUiTextDraw(vm.heading.c_str(), GH_TYPE_TITLE, GhUiCutTop(inner, headH), GH_ROLE_TEXT);
    if (bodyH && GhUiH(inner) > 0.f)
        GhUiParagraph(vm.body.c_str(), GH_TYPE_ITEM,
                      GhUiCutTop(inner, (std::min)(bodyH, GhUiH(inner))), GH_ROLE_TEXT);
    if (detailH && GhUiH(inner) > 0.f)
        GhUiTextDraw(vm.detail.c_str(), GH_TYPE_ITEM,
                     GhUiCutTop(inner, (std::min)(detailH, GhUiH(inner))), GH_ROLE_TEXT);
    if (noteH && GhUiH(inner) > 0.f)
        GhUiParagraph(vm.note.c_str(), GH_TYPE_SMALL,
                      GhUiCutTop(inner, (std::min)(noteH, GhUiH(inner))), GH_ROLE_TEXT_DIM);
    if (vm.choiceCount) {
        const float gap = 12.f * s;
        const float w = (GhUiW(choices) - gap * (float)(vm.choiceCount - 1)) / (float)vm.choiceCount;
        for (int i = 0; i < vm.choiceCount; ++i) {
            const float x = choices.left + (w + gap) * (float)i;
            const auto key = D2D1::RectF(x, choices.top, x + w, choices.bottom);
            GhUiFocusPaint motion(ghuimotion::Part::Choice, i, key, i == vm.sel);
            GhUiTaperedFill(key, i == vm.sel ? GH_ROLE_SELECTION : GH_ROLE_PANEL_ALT, 12.f * s);
            if (i == vm.sel) GhUiBladeFocus(key, accent);
            GhUiTextDraw(vm.choices[i].c_str(), GH_TYPE_SMALL, GhUiInset(key, 14.f * s, 0.f),
                         GH_ROLE_TEXT, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    if (vm.hintCount)
        GhUiHintBar(vm.hints, vm.hintCount, footer, DWRITE_TEXT_ALIGNMENT_CENTER);
}

} // namespace ghlayout_nexia

inline const GhUiLayout kGhUiLayoutNexiaConsole = {
    "nexia-console", "Nexia Console",
    &ghlayout_nexia::Chrome,
    &ghlayout_list::List,
    &ghlayout_nexia::Grid,
    &ghlayout_nexia::Modal,
    &ghlayout_nexia::Qr,
    &ghlayout_nexia::Progress,
    &ghlayout_nexia::Message,
    &ghlayout_nexia::Cols,
};
