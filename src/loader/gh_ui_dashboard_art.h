// Original dashboard illustrations shared by the native launcher and its preview host.
#pragma once
#include "gh_ui.h"

enum class GhMetroGlyph {
    Library, Installed, Recent, Play, Packages, Themes, Diagnostics,
    Downloads, Settings, Profile, Home, Search, Manage, Store, Sliders
};

namespace ghmetroart {

inline ID2D1Bitmap* ThemeBitmap(const wchar_t* filename, D2D1_SIZE_U size,
                                GhCom<ID2D1Bitmap>& bitmap, bool& attempted)
{
    if (!g_ghUi.dc || attempted) return bitmap.get();
    attempted = true;
    const int theme = GhThemeIndexOf("nexia-console");
    if (theme < 0) return nullptr;
    auto path = GhThemeAssetDir(g_ghThemes[theme]) + filename;
    // A saved colour or font edit shadows the entire packaged theme directory.
    // Keep using shipped illustrations when that edit contains only theme.json.
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        for (size_t i = 1; i < g_ghThemeRoots.size(); ++i) {
            auto shipped = g_ghThemeRoots[i] + L"nexia-console\\" + filename;
            if (GetFileAttributesW(shipped.c_str()) != INVALID_FILE_ATTRIBUTES) {
                path = std::move(shipped);
                break;
            }
        }
    }
    GhCom<IWICImagingFactory> wic;
    GhCom<IWICBitmapDecoder> decoder;
    GhCom<IWICBitmapFrameDecode> frame;
    GhCom<IWICFormatConverter> converter;
    UINT width = 0, height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                __uuidof(IWICImagingFactory), (void**)wic.put())) ||
        FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                    WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&width, &height)) ||
        width != size.width || height != size.height || FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA,
                    WICBitmapDitherTypeNone, nullptr, 0.f, WICBitmapPaletteTypeCustom))) return nullptr;

    // The atlas slices are in pixels. Explicit 96 DPI keeps them aligned even
    // when the desktop or console uses a different presentation DPI.
    const auto properties = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
    g_ghUi.dc->CreateBitmapFromWicBitmap(converter.get(), &properties, bitmap.put());
    return bitmap.get();
}

inline ID2D1Bitmap* Atlas()
{
    return ThemeBitmap(L"dashboard-atlas.png", D2D1::SizeU(1440,1482),
                       g_ghUi.dashboardAtlas, g_ghUi.dashboardAtlasTried);
}

inline bool HardwarePhoto(const D2D1_RECT_F& area, float captionTop)
{
    constexpr float width = 1536.f, height = 1024.f;
    auto* photo = ThemeBitmap(L"my-games.png", D2D1::SizeU(1536,1024),
                              g_ghUi.dashboardHardware, g_ghUi.dashboardHardwareTried);
    const float tileHeight = GhUiH(area);
    if (!photo || tileHeight <= 0 || GhUiW(area) <= 0) return false;

    // The physical objects occupy the top 68% of the master image. Reserve the
    // actual caption box first, including larger TV text and shorter tiles.
    float drawHeight = tileHeight;
    if (captionTop > area.top)
        drawHeight = (std::min)(drawHeight, (captionTop - area.top) / .70f);
    const float drawWidth = drawHeight * width / height;
    const float left = (area.left + area.right - drawWidth) * .5f;
    const float right = left + drawWidth, bottom = area.top + drawHeight;

    auto draw = [&](const D2D1_RECT_F& target, const D2D1_RECT_F& source) {
        g_ghUi.dc->DrawBitmap(photo,target,1.f,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,source);
    };
    // Extend only the empty studio backdrop at the edges of the wide Games
    // hub tile. The two consoles and controller retain their proportions.
    g_ghUi.dc->PushAxisAlignedClip(area,D2D1_ANTIALIAS_MODE_ALIASED);
    draw(D2D1::RectF(left,area.top,right,bottom),D2D1::RectF(0,0,width,height));
    if (left > area.left) {
        draw(D2D1::RectF(area.left,area.top,left,bottom),D2D1::RectF(0,0,1,height));
        draw(D2D1::RectF(right,area.top,area.right,bottom),D2D1::RectF(width-1,0,width,height));
    }
    if (bottom < area.bottom)
        draw(D2D1::RectF(area.left,bottom,area.right,area.bottom),D2D1::RectF(0,height-1,width,height));
    g_ghUi.dc->PopAxisAlignedClip();
    return true;
}

// Crop in source space so wide TV canvases and differently shaped feature tiles
// retain circular rings and the intended proportions of the controller.
inline void Cover(const D2D1_RECT_F& area, D2D1_RECT_F source, unsigned fallback, float opacity = 1.f)
{
    if (!g_ghUi.dc || GhUiW(area) <= 0 || GhUiH(area) <= 0) return;
    if (auto* image = Atlas()) {
        const float ratio = GhUiW(area) / GhUiH(area);
        const float cropX = (std::max)(0.f, (GhUiW(source) - GhUiH(source) * ratio) * .5f);
        const float cropY = (std::max)(0.f, (GhUiH(source) - GhUiW(source) / ratio) * .5f);
        source.left += cropX;
        source.right -= cropX;
        source.top += cropY;
        source.bottom -= cropY;
        g_ghUi.dc->DrawBitmap(image, area, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, source);
    } else {
        GhCom<ID2D1SolidColorBrush> brush;
        if (SUCCEEDED(g_ghUi.dc->CreateSolidColorBrush(D2D1::ColorF(fallback,opacity), brush.put())))
            g_ghUi.dc->FillRectangle(area, brush.get());
    }
}

} // namespace ghmetroart

inline void GhMetroBackdrop(const D2D1_RECT_F& fullScreen)
{
    GhUiDrawBackground();
    // Keep the original dashboard ribbons behind the navy theme, quiet enough
    // for TV text. Other installed themes retain their configured backgrounds.
    if (std::strcmp(GhThemeCurrent().layout,"nexia-console") == 0 && GhThemeCurrent().bgKind != GH_BG_IMAGE)
        ghmetroart::Cover(fullScreen, D2D1::RectF(0, 0, 1440, 810), 0x1B3449, .075f);
}

inline void GhMetroFeatureArt(const D2D1_RECT_F& area, bool library = true, float captionTop = 0.f)
{
    if (library && ghmetroart::HardwarePhoto(area,captionTop)) return;
    const float x = library ? 0.f : 720.f;
    ghmetroart::Cover(area, D2D1::RectF(x, 810, x + 720, 1290), 0x233b4b);
}

inline void GhMetroTileGlyph(const D2D1_RECT_F& area, GhMetroGlyph kind, bool darkInk = false)
{
    const float side = (std::min)(GhUiW(area), GhUiH(area));
    if (side <= 0.f) return;
    if (kind == GhMetroGlyph::Sliders) {
        if (!g_ghUi.dc) return;
        auto* pen = GhUiBrush(darkInk ? GH_ROLE_TEXT : GH_ROLE_TEXT_ON_SEL);
        if (!pen) return;
        const float x = (area.left+area.right)*.5f, y = (area.top+area.bottom)*.5f;
        constexpr float stops[] = {-.18f,.19f,-.04f};
        for (int i=0;i<3;++i) {
            const float cy = y+(i-1)*.255f*side;
            const float cx = x+stops[i]*side;
            const float radius = side*.071f;
            g_ghUi.dc->DrawLine(D2D1::Point2F(x-side*.39f,cy),D2D1::Point2F(cx-radius,cy),pen,side*.043f);
            g_ghUi.dc->DrawLine(D2D1::Point2F(cx+radius,cy),D2D1::Point2F(x+side*.39f,cy),pen,side*.043f);
            g_ghUi.dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx,cy),radius,radius),pen,side*.045f);
        }
        return;
    }
    if (kind == GhMetroGlyph::Store && g_ghUi.dc) {
        GhCom<ID2D1SolidColorBrush> ink;
        if (FAILED(g_ghUi.dc->CreateSolidColorBrush(D2D1::ColorF(darkInk ? 0x172737u : 0xFFFFFFu), ink.put()))) return;
        const float x = (area.left + area.right) * .5f, y = (area.top + area.bottom) * .5f;
        const auto handle = D2D1::Ellipse(D2D1::Point2F(x,y-side*.17f),side*.17f,side*.21f);
        g_ghUi.dc->DrawEllipse(handle,ink.get(),side*.051f);
        const auto bag = D2D1::RectF(x-side*.34f,y-side*.16f,x+side*.34f,y+side*.38f);
        g_ghUi.dc->FillRoundedRectangle(D2D1::RoundedRect(bag,side*.05f,side*.05f),ink.get());
        return;
    }
    if (auto* image = ghmetroart::Atlas()) {
        const float x = 96.f * static_cast<unsigned>(kind);
        const float y = darkInk ? 1386.f : 1290.f;
        const float left = (area.left + area.right - side) * .5f;
        const float top = (area.top + area.bottom - side) * .5f;
        // Bilinear sampling reaches outside a cell at fractional sizes. Trim a
        // transparent texel on each side to keep the feature art above row one
        // out of enlarged icons. Symmetric insets preserve the glyph center.
        const auto cell = D2D1::RectF(x + 1, y + 1, x + 95, y + 95);
        g_ghUi.dc->DrawBitmap(image, D2D1::RectF(left, top, left + side, top + side), 1.f,
                              D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, cell);
    }
}
