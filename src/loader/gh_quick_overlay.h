// Experimental guide sidebar and compact HUD. The UI thread paints into a CPU
// WIC bitmap. The guest present thread only copies a published immutable texture.
#pragma once
#include "gh_ui_quick_guide.h"
struct QuickTextures {
    com_ptr<ID3D11Texture2D> panel, hud, notice;
};
static QuickTextures g_quickTextures;
static std::mutex g_quickTexturesMu;
static std::atomic<bool> g_quickHasTextures{};
static std::wstring g_quickLastNotice;
static uint64_t g_quickNextNotice{}, g_quickNextMeasure{};
static ghquick::Measurement g_quickMeasure;
static std::optional<QuickPanelState> g_quickLastPanel;

static void OverlayQuickPublish(com_ptr<ID3D11Texture2D> QuickTextures::* slot, com_ptr<ID3D11Texture2D> tex)
{
    std::lock_guard lock(g_quickTexturesMu);
    g_quickTextures.*slot = std::move(tex);
    g_quickHasTextures.store(g_quickTextures.panel || g_quickTextures.hud || g_quickTextures.notice,
                             std::memory_order_relaxed);
}

static void OverlayQuickReset()
{
    g_ovlQuickHud = false;
    g_ovlDownloadsFromQuick = false;
    g_quickLastPanel.reset();
    g_quickLastNotice.clear();
    g_quickNextNotice = g_quickNextMeasure = 0;
    g_quickMeasure = {};
    std::lock_guard lock(g_quickTexturesMu);
    g_quickTextures = {};
    g_quickHasTextures.store(false,std::memory_order_relaxed);
}

static void OverlayQuickTick(bool force)
{
    const auto now = GhQuickNowUs();
    const bool due = now >= g_quickNextMeasure;
    if (due) {
        g_quickNextMeasure = now + 500'000;
        ghpresentation::FrameCadence frames;
        { std::lock_guard lock(g_quickFramesMu); frames = g_quickFrames; }
        g_quickMeasure = ghquick::Measure(frames,now);
        g_quickBusyUntilUs.store(g_quickMeasure.uneven ? now + 750'000 : 0,std::memory_order_relaxed);
    }
    if (due || force) {
        com_ptr<ID3D11Texture2D> hud;
        if (g_ovlQuickHud) {
            const auto used=GhBillAppUsedRaw(), limit=GhBillAppLimitRaw();
            OverlayWicTexture(kQuickHudW,kQuickHudH,hud,[&](ID2D1RenderTarget* rt) {
                return GhUiQuickHud(rt,g_quickMeasure,used,limit);
            });
        }
        OverlayQuickPublish(&QuickTextures::hud,std::move(hud));
    }
    if (g_overlayOpen && g_ovlPage == kOvlQuick) {
        const bool hasLook = g_guestInputReady.load() && g_kmRemapOn && g_ghProf.bind[GH_SRC_RS].kind==GH_TGT_MOUSE;
        const QuickPanelState panel{g_ovlQuickRow,hasLook ? g_ghProf.sens : -1,GhQuickGameVolume(),g_ovlQuickHud};
        if (g_quickLastPanel != panel && (force || due)) {
            com_ptr<ID3D11Texture2D> tex;
            if (OverlayWicTexture(kQuickPanelW,kQuickPanelH,tex,[&](ID2D1RenderTarget* rt) {
                return GhUiQuickPanel(rt,panel);
            })) {
                g_quickLastPanel=panel;
                OverlayQuickPublish(&QuickTextures::panel,std::move(tex));
            }
        }
    } else if (g_quickLastPanel) {
        g_quickLastPanel.reset();
        OverlayQuickPublish(&QuickTextures::panel,{});
    }
    if (now >= g_quickNextNotice) {
        g_quickNextNotice = now + 200'000;
        const auto text = GhConsoleNoticeText();
        if (text != g_quickLastNotice) {
            com_ptr<ID3D11Texture2D> tex;
            if (text.empty() || OverlayWicTexture(kQuickNoticeW,kQuickNoticeH,tex,[&](ID2D1RenderTarget* rt){
                QuickPaint p(rt,kQuickNoticeW,kQuickNoticeH);
                if (!p.brush) return false;
                p.Fill(GH_ROLE_ACCENT,0,0,4,kQuickNoticeH);
                p.Text(text,GH_TYPE_SMALL,GH_ROLE_TEXT,16,0,kQuickNoticeW-12,kQuickNoticeH);
                return true;
            })) {
                g_quickLastNotice=text;
                OverlayQuickPublish(&QuickTextures::notice,std::move(tex));
            }
        }
    }
}

static void OverlayQuickBlit(ID3D11Resource* dst)
{
    if (!g_quickHasTextures.load(std::memory_order_relaxed)) return;
    QuickTextures frames;
    { std::lock_guard lock(g_quickTexturesMu); frames=g_quickTextures; }
    const UINT w=g_gfx.rtW, h=g_gfx.rtH;
    auto copy = [&](ID3D11Texture2D* texture, UINT width, UINT height, UINT x, UINT y) {
        if (!texture || x>=w || y>=h) return;
        D3D11_BOX box{0,0,0,(std::min)(width,w-x),(std::min)(height,h-y),1};
        g_gfx.d11ctx->CopySubresourceRegion(dst,0,x,y,0,texture,0,&box);
    };
    const UINT right = w > kQuickHudW+18 ? w-kQuickHudW-18 : 0;
    if (!g_overlayOpen)
        copy(frames.hud.get(),kQuickHudW,kQuickHudH,right,12);
    if (g_overlayOpen && g_ovlPage == kOvlQuick)
        copy(frames.panel.get(),kQuickPanelW,kQuickPanelH,12,h > kQuickPanelH ? (h-kQuickPanelH)/2 : 0);
    copy(frames.notice.get(),kQuickNoticeW,kQuickNoticeH,12,h > kQuickNoticeH+12 ? h-kQuickNoticeH-12 : 0);
}
