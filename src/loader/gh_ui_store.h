// Shared by the console picker and the off-console renderer.
#pragma once
#include "gh_ui_layouts.h"

inline bool GhUiStoreText(D2D1_RECT_F body, uint32_t app, const wchar_t* heading, const wchar_t* copy, float& scroll)
{
    const float scale = g_ghUi.textScale;
    const float gap = 22.f * scale;
    const float coverWidth = (std::min)({GhUiW(body) * 0.27f, GhUiH(body) / 1.5f, 410.f * scale});
    if (coverWidth >= 120.f * scale) {
        const auto cover = D2D1::RectF(body.right - coverWidth, body.top, body.right, body.top + 1.5f * coverWidth);
        if (GhUiArtDraw(cover, app, GH_ART_COVER, 1.f, 0.4f)) {
            GhUiStroke(cover, GH_ROLE_EDGE, 0.f, GhThemeCurrent().stroke);
            body.right = cover.left - gap;
        }
    }
    // Limit line length on a TV and size each card to its actual contents.
    body.right = body.left + (std::min)(GhUiW(body), 1240.f * scale);
    auto inner = GhUiInset(body, 30.f * scale, 22.f * scale);
    const auto head = GhUiCutTop(inner, GhUiLineHeight(GH_TYPE_TITLE) + 8.f * scale);
    inner.top += 12.f * scale;
    inner.right -= 8.f * scale;
    const float height = GhUiParagraphHeight(copy, GH_TYPE_ITEM, GhUiW(inner)) + 3.f;
    inner.bottom = (std::min)(inner.bottom, inner.top + height);
    if (GhUiH(inner) <= 0) return false;
    body.bottom = inner.bottom + 22.f * scale;
    GhUiPanel(body);
    GhUiFill(D2D1::RectF(body.left, body.top, body.left + 4.f * scale, body.bottom), GH_ROLE_ACCENT, 0.f);
    GhUiTextDraw(heading, GH_TYPE_TITLE, head, GH_ROLE_TEXT);
    const float view = GhUiH(inner), range = (std::max)(0.f, height - view);
    scroll = std::clamp(scroll, 0.f, range);
    if (range > 1.f) {
        auto track = D2D1::RectF(inner.right + 10.f*scale, inner.top, inner.right + 14.f*scale, inner.bottom);
        GhUiFill(track, GH_ROLE_EDGE, 0.f);
        const float thumb = view * view / height;
        track.top += (view - thumb) * scroll / range;
        track.bottom = track.top + thumb;
        GhUiFill(track, GH_ROLE_ACCENT, 0.f);
    }
    g_ghUi.dc->PushAxisAlignedClip(inner, D2D1_ANTIALIAS_MODE_ALIASED);
    GhUiParagraph(copy, GH_TYPE_ITEM, D2D1::RectF(inner.left, inner.top-scroll, inner.right, inner.top-scroll+height), GH_ROLE_TEXT_DIM);
    g_ghUi.dc->PopAxisAlignedClip();
    return range > 1.f;
}

// Changing the footer may change the viewport height. Redraw only when the
// measured scroll range changes whether the footer needs a navigation hint.
inline void GhUiStoreTextPage(const GhUiChrome& header, uint32_t app, const wchar_t* heading,
                              const wchar_t* copy, float& scroll, bool& scrollHint, bool canScroll)
{
    const float requestedScroll = scroll;
    auto draw = [&](bool showScroll) {
        auto chrome = header;
        if (showScroll) chrome.addHint(GH_GLYPH_UPDOWN, L"Scroll");
        chrome.addHint(GH_GLYPH_B, L"Back");
        scroll = requestedScroll;
        return GhUiStoreText(GhUiPageChrome(chrome), app, heading, copy, scroll);
    };
    const bool shown = canScroll && scrollHint;
    const bool overflow = draw(shown);
    scrollHint = canScroll && overflow;
    if (scrollHint != shown) draw(scrollHint);
}
