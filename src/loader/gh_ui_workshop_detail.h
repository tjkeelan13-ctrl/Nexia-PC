// The image surface and paragraph share real content measurements at every TV scale.
#pragma once
#include "gh_ui_layouts.h"
struct GhWorkshopDetailView {
    const wchar_t* title;
    const wchar_t* state;
    const wchar_t* description;
    const wchar_t* imageStatus;
    ID2D1Bitmap* picture;
    unsigned pictures;
    unsigned index;
    bool subscribed;
    bool enabled;
};
inline void GhUiWorkshopDetail(const GhWorkshopDetailView& vm, float& offset)
{
    GhUiBackground();
    GhUiChrome chrome;
    chrome.title.set(L"Workshop");
    chrome.subline.setElided(vm.state);
    chrome.addHint(GH_GLYPH_A, vm.subscribed ? L"Unsubscribe" : L"Subscribe");
    chrome.addHint(GH_GLYPH_X, vm.enabled ? L"Disable" : L"Enable");
    if (vm.pictures > 1) chrome.addHint(GH_GLYPH_LEFTRIGHT,L"Pictures");
    chrome.addHint(GH_GLYPH_UPDOWN,L"Scroll"); chrome.addHint(GH_GLYPH_B,L"Back");
    auto pane = ghlayout_nexia::Chrome(chrome);
    const float pad = 18.f * g_ghUi.textScale;
    if (GhUiH(pane) < pad || GhUiW(pane) < pad) return;
    const bool media = vm.pictures > 0;
    if (media) {
        auto art = pane; art.right = pane.left + GhUiW(pane)*.45f;
        GhUiFill(art,GH_ROLE_PANEL,0);
        std::wstring caption = std::to_wstring(vm.index+1) + L" / " + std::to_wstring(vm.pictures);
        const float line = GhUiLineHeight(GH_TYPE_SMALL);
        GhUiTextDraw(caption.c_str(),GH_TYPE_SMALL,D2D1::RectF(art.left+pad,art.bottom-line-pad*.5f,art.right-pad,art.bottom),GH_ROLE_TEXT);
        art = GhUiInset(art,pad,pad); art.bottom -= line;
        if (vm.picture) {
            const auto sz = vm.picture->GetSize();
            if (sz.width>0 && sz.height>0) {
                const float scale=(std::min)(GhUiW(art)/sz.width,GhUiH(art)/sz.height);
                const float x=(art.left+art.right-sz.width*scale)*.5f, y=(art.top+art.bottom-sz.height*scale)*.5f;
                g_ghUi.dc->DrawBitmap(vm.picture,D2D1::RectF(x,y,x+sz.width*scale,y+sz.height*scale));
            }
        } else GhUiTextDraw(vm.imageStatus,GH_TYPE_SMALL,art,GH_ROLE_TEXT_DIM,DWRITE_TEXT_ALIGNMENT_CENTER);
        pane.left += GhUiW(pane)*.45f + pad*.55f;
    }
    GhUiFill(pane,GH_ROLE_PANEL,0);
    auto body=GhUiInset(pane,pad,pad);
    const float head=GhUiParagraphHeight(vm.title,GH_TYPE_TITLE,GhUiW(body));
    const float words=GhUiParagraphHeight(vm.description,GH_TYPE_ITEM,GhUiW(body));
    offset=std::clamp(offset,0.f,(std::max)(0.f,head+pad+words-GhUiH(body)));
    g_ghUi.dc->PushAxisAlignedClip(body,D2D1_ANTIALIAS_MODE_ALIASED);
    const float y=body.top-offset;
    GhUiParagraph(vm.title,GH_TYPE_TITLE,D2D1::RectF(body.left,y,body.right,y+head+2),GH_ROLE_TEXT);
    GhUiParagraph(vm.description,GH_TYPE_ITEM,D2D1::RectF(body.left,y+head+pad,body.right,y+head+pad+words+2),GH_ROLE_TEXT_DIM);
    g_ghUi.dc->PopAxisAlignedClip();
}
