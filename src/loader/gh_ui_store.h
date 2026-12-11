// One scroll surface for the hero, play record, actions, Steam listing and media.
#pragma once
#include "gh_title_scroll.h"
#include "gh_ui_layouts.h"

struct GhTitleListing {
    std::wstring description, credits, rating, ratingCount;
    std::vector<std::wstring> trailers;
    enum Field { Playtime, Note, Description, Credits, Rating };
    struct Measurement { std::wstring text; IDWriteTextFormat* format = nullptr; float width = -1, height = 0; };
    Measurement measured[5];
    float Height(Field field, const wchar_t* text, int type, float width) {
        auto& m = measured[field];
        auto* font = GhUiFormat(type);
        if (m.width != width || m.format != font || m.text != text)
            m = {text, font, width, GhUiParagraphHeight(text, type, width)};
        return m.height;
    }
};

struct GhTitleVideo {
    int trailer = -1;
    const wchar_t* action = L"Watch trailer";
    const wchar_t* status = L"";
    const wchar_t* time = L"";
    bool canSkip = false;
    void* context = nullptr;
    void (*draw)(void*, const D2D1_RECT_F&) = nullptr;
};

// Render the same video frame into the screen. The player owns aspect fitting
// and leaves any unused space black; the controls stay inside the TV safe area.
inline void GhUiFullscreenTrailer(const GhTitleVideo& video)
{
    const auto screen = GhUiScreen();
    const auto safe = GhUiSafe();
    GhUiFill(screen, GH_ROLE_BLACK, 0);
    if (video.draw) video.draw(video.context, screen);
    else GhUiTextDraw(video.status, GH_TYPE_ITEM, safe, GH_ROLE_WHITE, DWRITE_TEXT_ALIGNMENT_CENTER);

    GhUiHint hints[3]{};
    hints[0].glyph = GH_GLYPH_A;
    hints[0].label.set(video.action);
    hints[1].glyph = GH_GLYPH_B;
    hints[1].label.set(L"Back");
    hints[2].glyph = GH_GLYPH_LEFTRIGHT;
    hints[2].label.set(L"Skip 10s");
    const int count = video.canSkip ? 3 : 2;
    const float line = GhUiLineHeight(GH_TYPE_SMALL) + 12.f*g_ghUi.textScale;
    const auto bar = D2D1::RectF(safe.left,safe.bottom-line,safe.right,safe.bottom);
    const float timeWidth = GhUiMeasure(video.time, GH_TYPE_SMALL);
    const bool wrap = GhUiHintsWidth(hints,count) + timeWidth + 24.f*g_ghUi.textScale > GhUiW(bar);
    const float timeBottom = wrap ? bar.top : bar.bottom;
    GhUiScrimUp(D2D1::RectF(screen.left,timeBottom-2.f*line,screen.right,screen.bottom),.95f);
    GhUiHintBar(hints,count,bar,DWRITE_TEXT_ALIGNMENT_LEADING,GH_ROLE_WHITE);
    GhUiTextDraw(video.time, GH_TYPE_SMALL, D2D1::RectF(safe.left,timeBottom-line,safe.right,timeBottom),
                 GH_ROLE_WHITE,DWRITE_TEXT_ALIGNMENT_TRAILING);
}

// This tray remains in the safe area when the article scrolls or a trailer plays.
struct GhTitleTransfer {
    std::wstring phase, amount, download, read, write;
    float percent = 0;
};

inline void GhDrawTitleTransfer(D2D1_RECT_F& view, const GhTitleTransfer& transfer)
{
    const float s = g_ghUi.textScale, pad = 12.f * s;
    const float line = GhUiLineHeight(GH_TYPE_SMALL);
    const float h = 2 * line + 3 * pad + 5 * s;
    const auto tray = D2D1::RectF(view.left, view.bottom - h, view.right, view.bottom);
    view.bottom = tray.top - 6 * s;
    GhUiFill(tray, GH_ROLE_PANEL_ALT, 0);
    const float left = tray.left + pad, right = tray.right - pad;
    const float top = tray.top + pad, mid = left + (right-left) * .45f;
    GhUiTextDraw(transfer.phase.c_str(), GH_TYPE_SMALL, D2D1::RectF(left,top,mid,top+line), GH_ROLE_TEXT);
    GhUiTextDraw(transfer.amount.c_str(), GH_TYPE_SMALL, D2D1::RectF(mid,top,right,top+line),
                 GH_ROLE_TEXT_DIM,DWRITE_TEXT_ALIGNMENT_TRAILING);
    const auto track = D2D1::RectF(left,top+line+pad*.5f,right,top+line+pad*.5f+5*s);
    GhUiFill(track, GH_ROLE_EDGE, 0);
    if (transfer.percent > 0)
        GhUiFill(D2D1::RectF(left,track.top,left + (right-left) * transfer.percent / 100.f,track.bottom),GH_ROLE_ACCENT,0);
    const float col = (right-left) / 3.f, y = track.bottom + pad*.5f;
    auto metric = [&](const wchar_t* label, const std::wstring& value, int i) {
        const auto text = std::wstring(label) + L"  " + value;
        GhUiTextDraw(text.c_str(), GH_TYPE_SMALL, D2D1::RectF(left+col*i,y,left+col*(i+1)-pad*.5f,y+line),GH_ROLE_TEXT);
    };
    metric(col < 350 * s ? L"Net" : L"Download", transfer.download, 0);
    metric(L"Read", transfer.read, 1);
    metric(L"Write", transfer.write, 2);
}

inline void GhUiGamePage(const GhUiModalVM& vm, GhTitleListing& listing,
                         ghtitle::Scroll& scroll, const GhTitleVideo& video = {}, bool animate = false,
                         const GhTitleTransfer* transfer = nullptr)
{
    const float s = g_ghUi.textScale;
    const float gap = 16.f * s, pad = 24.f * s;
    GhUiBackground(vm.heading.c_str());
    auto view = ghlayout_nexia::Frame();
    ghlayout_nexia::Footer(view, vm.hints, vm.hintCount);
    if (transfer) GhDrawTitleTransfer(view, *transfer);
    if (GhUiW(view) < 1.f || GhUiH(view) < 1.f) return;

    const float width = GhUiW(view), viewport = GhUiH(view);
    float heroH = (std::max)(GhUiLineHeight(GH_TYPE_TITLE) * 1.9f,
                                   (std::min)(width / 3.15f, viewport * .46f));
    if (transfer) heroH = (std::min)(heroH, viewport * .42f);
    const float left = view.left + pad, right = view.right - pad;
    const float innerW = (std::max)(1.f, right - left);
    const float headingH = GhUiLineHeight(GH_TYPE_ITEM);
    const float smallH = GhUiLineHeight(GH_TYPE_SMALL);
    const float playH = (std::max)(52.f * s, headingH + 12.f * s);
    const float coverW = (std::min)({width * .16f, heroH * .67f, 208.f * s});
    const float factsX = left + coverW + pad;
    const float factsW = (std::max)(1.f, right - factsX);
    const float playtimeH = listing.Height(GhTitleListing::Playtime, vm.detail.c_str(), GH_TYPE_SMALL, factsW);
    const bool play = vm.choiceCount && !vm.choices[0].empty();
    const float factsY = heroH + gap;
    const float actionY = factsY + playtimeH + (playtimeH > 0 ? gap * .5f : 0);
    const float noteY = actionY + (play ? playH + gap * .65f : 0.f);
    const float noteH = listing.Height(GhTitleListing::Note, vm.note.c_str(), GH_TYPE_SMALL, factsW);
    const float overviewEnd = (std::max)(noteY + noteH, heroH + coverW * .38f) + pad;
    const float readable = (std::min)(innerW, 1190.f * s);
    float next = overviewEnd;
    auto section = [&](GhTitleListing::Field field, const std::wstring& text) {
        const float top = next;
        if (!text.empty()) next += headingH + gap * .55f +
            listing.Height(field, text.c_str(), GH_TYPE_ITEM, readable) + pad;
        return top;
    };
    const float aboutY = section(GhTitleListing::Description, listing.description);
    const float creditsY = next;
    if (!listing.credits.empty()) next += listing.Height(GhTitleListing::Credits, listing.credits.c_str(), GH_TYPE_SMALL, readable) + pad;
    const float reviewsY = section(GhTitleListing::Rating, listing.rating);
    const float countY = next;
    if (!listing.ratingCount.empty()) next += smallH + gap;
    const float mediaY = next;
    const float mediaH = (std::min)(innerW * .43f * 9.f / 16.f, viewport * .54f);
    const float cardH = (std::max)(mediaH, 2.f * headingH + gap * 2.f);
    if (!listing.trailers.empty()) next += headingH + gap * .7f;
    const float cardsY = next;
    const float stride = cardH + gap;
    next += stride * static_cast<float>(listing.trailers.size());
    scroll.Build(next + gap * .5f, viewport, cardsY, stride, static_cast<int>(listing.trailers.size()),
                 listing.description.empty() ? -1.f : aboutY, listing.rating.empty() ? -1.f : reviewsY);
    const auto focus = scroll.Current();
    const float offset = scroll.Offset(GetTickCount64(), animate && g_ghUiMotionEnabled);
    const float origin = view.top - offset;
    auto rect = [&](float x, float y, float r, float bottom) { return D2D1::RectF(x, origin + y, r, origin + bottom); };
    auto visible = [&](float y, float bottom) { return origin + bottom > view.top && origin + y < view.bottom; };

    GhUiFill(view, GH_ROLE_PANEL, 0);
    // Keep the owned title's artwork behind the article as the banner scrolls away.
    const float end = scroll.stops.back().offset;
    GhUiArtDraw(view, vm.appId, GH_ART_HERO, .095f, .25f + (end > 0 ? .4f * offset / end : 0.f));
    auto* dc = g_ghUi.dc;
    dc->PushAxisAlignedClip(view, D2D1_ANTIALIAS_MODE_ALIASED);
    if (visible(0, overviewEnd)) {
        if (visible(0, heroH)) {
            const auto hero = rect(view.left, 0, view.right, heroH);
            GhUiFill(hero, GH_ROLE_PANEL_ALT, 0);
            if (!GhUiArtDraw(hero, vm.appId, GH_ART_HERO, 1.f, .3f)) {
                GhUiTaperedFill(rect(view.left, 0, left + width * .62f, heroH), GH_ROLE_SELECTION, 64.f * s);
                GhUiSteelFins(hero, s);
            }
            GhUiScrimUp(hero, .92f);
            const float titleH = GhUiLineHeight(GH_TYPE_TITLE);
            const float titleTop = heroH - gap - titleH;
            if (vm.hasChip) GhUiBadgeDraw(vm.chip, factsX, origin + titleTop - gap - GhUiLineHeight(GH_TYPE_KEY)*.35f);
            GhUiTextDraw(vm.heading.c_str(), GH_TYPE_TITLE, rect(factsX, titleTop, right, heroH - gap * .5f), GH_ROLE_WHITE);
        }
        const float coverY = heroH - coverW * 1.12f;
        const auto cover = rect(left, coverY, left + coverW, coverY + coverW * 1.5f);
        if (!GhUiArtDraw(cover, vm.appId, GH_ART_COVER, 1.f, .4f))
            ghlayout_cabinet::Plate(cover, vm.heading.c_str(), false);
        GhUiStroke(cover, GH_ROLE_EDGE, 0.f, GhThemeCurrent().stroke);
        GhUiParagraph(vm.detail.c_str(), GH_TYPE_SMALL, rect(factsX, factsY, right, factsY + playtimeH + 2.f), GH_ROLE_TEXT);
        if (play) {
            const int count = vm.choiceCount;
            const float slot = (factsW - gap * (count - 1)) / count;
            float x = factsX;
            for (int i = 0; i < count; ++i) {
                const float w = (std::min)(slot, (std::max)(232.f * s, GhUiMeasure(vm.choices[i].c_str(), GH_TYPE_ITEM) + 100.f * s));
                const auto button = rect(x, actionY, x + w, actionY + playH);
                const bool selected = scroll.index == 0 && vm.sel == i;
                GhUiFocusPaint motion(ghuimotion::Part::Choice, i, button, selected);
                GhUiTaperedFill(button, selected ? GH_ROLE_ACCENT : GH_ROLE_SELECTION, gap);
                const int ink = selected ? GH_ROLE_BG : GH_ROLE_TEXT_ON_SEL;
                auto caption = GhUiInset(button, gap, 0);
                if (selected) caption.left += GhUiGlyphDraw(GH_GLYPH_A, caption.left, (button.top + button.bottom) * .5f, ink) + gap;
                GhUiTextDraw(vm.choices[i].c_str(), GH_TYPE_ITEM, caption, ink);
                x += w + gap;
            }
        }
        GhUiParagraph(vm.note.c_str(), GH_TYPE_SMALL, rect(factsX, noteY, right, noteY + noteH + 2.f), GH_ROLE_TEXT_DIM);
    }

    auto header = [&](const wchar_t* name, float y) {
        const auto box = rect(left, y, right, y + headingH);
        const float line = left + GhUiMeasure(name, GH_TYPE_ITEM) + gap;
        GhUiTextDraw(name, GH_TYPE_ITEM, box, GH_ROLE_TEXT);
        if (line < right) ghlayout_nexia::Rule(line, right, (box.top + box.bottom) * .5f);
    };
    if (!listing.description.empty() && visible(aboutY, creditsY)) {
        header(L"About this game", aboutY);
        GhUiParagraph(listing.description.c_str(), GH_TYPE_ITEM, rect(left, aboutY + headingH + gap*.55f, left + readable, creditsY), GH_ROLE_TEXT_DIM);
    }
    if (!listing.credits.empty() && visible(creditsY, reviewsY))
        GhUiParagraph(listing.credits.c_str(), GH_TYPE_SMALL, rect(left, creditsY, left + readable, reviewsY), GH_ROLE_TEXT_DIM);
    if (!listing.rating.empty() && visible(reviewsY, countY)) {
        header(L"Steam player reviews", reviewsY);
        GhUiParagraph(listing.rating.c_str(), GH_TYPE_ITEM, rect(left, reviewsY + headingH + gap*.55f, left + readable, countY), GH_ROLE_ACCENT);
    }
    if (!listing.ratingCount.empty() && visible(countY, mediaY))
        GhUiTextDraw(listing.ratingCount.c_str(), GH_TYPE_SMALL, rect(left, countY, right, countY+smallH), GH_ROLE_TEXT_DIM);
    if (!listing.trailers.empty() && visible(mediaY, cardsY)) header(L"Trailers", mediaY);
    for (size_t i = 0; i < listing.trailers.size(); ++i) {
        const float y = cardsY + stride * static_cast<float>(i);
        if (!visible(y, y + cardH)) continue;
        const auto card = rect(left, y, right, y + cardH);
        const bool selected = focus.trailer == static_cast<int>(i);
        GhUiFocusPaint motion(ghuimotion::Part::Choice, static_cast<unsigned>(i) + 4, card, selected);
        GhUiFill(card, selected ? GH_ROLE_SELECTION : GH_ROLE_PANEL_ALT, 0);
        const float thumbW = mediaH * 16.f / 9.f;
        const auto movieBox = rect(left, y, left + thumbW, y + cardH);
        GhUiFill(movieBox, GH_ROLE_BLACK, 0);
        const bool playing = video.trailer == static_cast<int>(i);
        if (playing && video.draw) video.draw(video.context, movieBox);
        else {
            if (!GhUiArtDraw(movieBox, vm.appId, GH_ART_HERO, .48f, .5f)) GhUiSteelFins(movieBox, s);
            GhUiTextDraw(playing ? video.status : L"▶", playing ? GH_TYPE_SMALL : GH_TYPE_TITLE, GhUiInset(movieBox, gap, 0),
                         GH_ROLE_WHITE, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        const float tx = movieBox.right + gap;
        const int ink = selected ? GH_ROLE_TEXT_ON_SEL : GH_ROLE_TEXT;
        const float actionTop = y + cardH - smallH - gap;
        const bool showTime = playing && *video.time;
        const float textEnd = showTime ? actionTop - smallH - gap*.25f : actionTop;
        GhUiParagraph(listing.trailers[i].c_str(), GH_TYPE_ITEM, rect(tx, y + gap*.5f, right - gap, textEnd), ink);
        if (showTime) GhUiTextDraw(video.time, GH_TYPE_SMALL, rect(tx,textEnd,right-gap,actionTop),ink);
        const auto action = rect(tx, y + cardH - smallH - gap, right - gap, y + cardH - gap*.5f);
        float x = action.left;
        if (selected) x += GhUiGlyphDraw(GH_GLYPH_A, x, (action.top + action.bottom)*.5f, ink) + gap*.65f;
        GhUiTextDraw(playing ? video.action : L"Watch trailer", GH_TYPE_SMALL,
                     D2D1::RectF(x, action.top, action.right, action.bottom), ink);
        if (selected) GhUiStroke(card, GH_ROLE_ACCENT, 0, 3.f * s);
    }
    dc->PopAxisAlignedClip();
    if (end > 1.f) {
        const float thumb = viewport * viewport / (end + viewport);
        const float y = view.top + (viewport-thumb) * offset / end;
        GhUiFill(D2D1::RectF(view.right - 4.f*s, y, view.right, y + thumb), GH_ROLE_ACCENT, 0);
    }
    GhUiRevealMenu(ghuimotion::MenuPage::Game, vm.appId);
}
