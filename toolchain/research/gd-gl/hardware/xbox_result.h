// Standalone CoreWindow probe HUD. Text is drawn with DirectWrite onto a CPU
// bitmap; the preview is the last real WGL frame accepted by the presenter.
#pragma once
#include "../presentation/corewindow_present.h"
#include "hud_pixels.h"
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <array>
#include <vector>
#include <string>

namespace nexiagl {
using Microsoft::WRL::ComPtr;
enum class Screen { Ready, Running, Result };

struct VerifiedFrame {
    CoreWindowPresenter& presenter;
    std::array<unsigned char, 37 * 19 * 4> bgra{};
    bool available = false;

    static int NEXIA_GL_CALL Submit(void* user, const unsigned char* bytes, size_t count,
        uint32_t w, uint32_t h, uint32_t pitch, NexiaGlRowOrigin origin) {
        auto& frame = *static_cast<VerifiedFrame*>(user);
        if (w != 37 || h != 19 || pitch != w * 4 || count != pitch * h) return 0;
        if (!CoreWindowPresenter::Submit(&frame.presenter, bytes, count, w, h, pitch, origin)) return 0;
        for (unsigned y = 0; y < h; ++y) {
            const auto* row = bytes + pitch * (origin == NEXIA_GL_TOP_DOWN ? y : h - 1 - y);
            for (unsigned x = 0; x < w; ++x) {
                auto* dest = frame.bgra.data() + 4 * (y * w + x);
                dest[0] = row[4*x+2]; dest[1] = row[4*x+1];
                dest[2] = row[4*x]; dest[3] = row[4*x+3];
            }
        }
        frame.available = true;
        return 1;
    }
};

// DirectWrite can create a format for an absent family and still paint no
// glyphs. Resolve a family from the collection that will render the HUD.
inline HRESULT HudFontFamily(IDWriteFontCollection* fonts, std::wstring& name) {
    for (const wchar_t* preferred : {L"Segoe UI", L"Arial", L"DejaVu Sans", L"Liberation Sans"}) {
        UINT32 index = 0;
        BOOL exists = FALSE;
        if (SUCCEEDED(fonts->FindFamilyName(preferred, &index, &exists)) && exists) {
            name = preferred;
            return S_OK;
        }
    }
    const UINT32 count = fonts->GetFontFamilyCount();
    for (UINT32 i = 0; i < count; ++i) {
        ComPtr<IDWriteFontFamily> family;
        ComPtr<IDWriteFont> regular;
        BOOL hasLetter = FALSE;
        if (FAILED(fonts->GetFontFamily(i, &family)) ||
            FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                DWRITE_FONT_STYLE_NORMAL, &regular)) ||
            FAILED(regular->HasCharacter(L'A', &hasLetter)) || !hasLetter) continue;
        ComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(family->GetFamilyNames(&names)) || !names->GetCount()) continue;
        wchar_t first[256]{};
        if (SUCCEEDED(names->GetString(0, first, UINT32(std::size(first)))) && first[0]) {
            name = first;
            return S_OK;
        }
    }
    return DWRITE_E_NOFONT;
}

class ResultHud {
public:
    static constexpr UINT Width = 960, Height = 540;
    HRESULT Initialize(const VerifiedFrame& frame) {
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&wic));
        if (FAILED(hr)) return hr;
        hr = wic->CreateBitmap(Width, Height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &canvas);
        if (FAILED(hr)) return hr;
        ComPtr<ID2D1Factory> d2d;
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf());
        if (FAILED(hr)) return hr;
        const auto pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, pixelFormat, 96, 96);
        hr = d2d->CreateWicBitmapRenderTarget(canvas.Get(), properties, &target);
        if (FAILED(hr)) return hr;
        hr = target->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF), &brush);
        if (FAILED(hr)) return hr;
        ComPtr<IDWriteFactory> dw;
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown**>(dw.GetAddressOf()));
        if (FAILED(hr)) return hr;
        ComPtr<IDWriteFontCollection> fonts;
        hr = dw->GetSystemFontCollection(&fonts);
        if (FAILED(hr)) return hr;
        std::wstring family;
        hr = HudFontFamily(fonts.Get(), family);
        if (FAILED(hr)) return hr;
        hr = dw->CreateTextFormat(family.c_str(), fonts.Get(), DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                  DWRITE_FONT_STRETCH_NORMAL, 38, L"en-US", &heading);
        if (FAILED(hr)) return hr;
        hr = dw->CreateTextFormat(family.c_str(), fonts.Get(), DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                  DWRITE_FONT_STRETCH_NORMAL, 23, L"en-US", &body);
        if (FAILED(hr)) return hr;
        if (frame.available) {
            hr = target->CreateBitmap(D2D1::SizeU(37,19), frame.bgra.data(), 37*4,
                                      D2D1::BitmapProperties(pixelFormat), &preview);
            if (FAILED(hr)) return hr;
        }
        pixels.resize(size_t(Width) * Height * 4);
        return S_OK;
    }

    HRESULT Draw(CoreWindowPresenter& presenter, Screen screen, bool chooseRun, const char* gl,
                 const char* gpu, const char* adapter, const char* shaderModel, bool readback) {
        const bool canRun = std::strcmp(gl, "passed") == 0;
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0x101C2A));
        Text(L"Nexia PC   /   OpenGL test", 54, 45, 600, 93, 0xA6C4DA, body.Get());
        const wchar_t* title = screen == Screen::Ready ? (canRun ? L"Desktop OpenGL passed" : L"Desktop OpenGL stopped") :
                               screen == Screen::Running ? L"Running GPU test…" : L"GPU test result";
        Text(title, 54, 104, 910, 167, 0xFFFFFF, heading.Get());
        if (preview) target->DrawBitmap(preview.Get(), D2D1::RectF(54,188,350,340), 1,
                                       D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        const float left = preview ? 380.f : 54.f;
        std::wstring detail;
        if (screen == Screen::Running) detail = L"Waiting for shader model 6.0 compute readback.";
        else if (screen == Screen::Result) detail = L"Shader model 6.0 execution: " + std::wstring(winrt::to_hstring(gpu));
        else if (!canRun) detail = L"OpenGL stage: " + std::wstring(winrt::to_hstring(gl));
        else detail = L"The green corner is part of the frame rendered by OpenGL.";
        Text(detail, left, 184, 905, 262, 0xFAFCFF, body.Get());
        Text(L"D3D adapter: " + std::wstring(winrt::to_hstring(adapter)), left, 268, 905, 305, 0xB5D0E2, body.Get());
        Text(L"Reported shader model: " + std::wstring(winrt::to_hstring(shaderModel)), left, 310, 905, 352, 0xB5D0E2, body.Get());
        if (screen != Screen::Running) {
            Button(L"Close", 54, !chooseRun || screen==Screen::Result);
            if (screen == Screen::Ready && canRun) Button(L"Run GPU test", 315, chooseRun);
        }
        Text(screen == Screen::Running ? L"B  Close" : L"D-pad / left stick  Move     A  Select     B  Back",
             54, 469, 910, 508, 0xB6D0E4, body.Get());
        HRESULT hr = target->EndDraw();
        if (FAILED(hr)) return hr;
        hr = canvas->CopyPixels(nullptr, Width*4, static_cast<UINT>(pixels.size()), pixels.data());
        if (FAILED(hr)) return hr;
        for (size_t i=0; i < pixels.size(); i+=4) std::swap(pixels[i], pixels[i+2]);
        if (!CoreWindowPresenter::Submit(&presenter,pixels.data(),pixels.size(),Width,Height,Width*4,NEXIA_GL_TOP_DOWN))
            return presenter.LastStatus();
        if (!HudPixelsPresent(pixels.data(),Width,Height,screen != Screen::Running,
                              screen == Screen::Ready && canRun,chooseRun)) return E_FAIL;
        return readback ? presenter.CheckUploadedFrame(pixels.data(),Width,Height) : S_OK;
    }
private:
    void Text(const std::wstring& text, float x, float y, float right, float bottom,
              UINT32 color, IDWriteTextFormat* font) {
        brush->SetColor(D2D1::ColorF(color));
        target->DrawText(text.data(), static_cast<UINT32>(text.size()), font,
                         D2D1::RectF(x,y,right,bottom),brush.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    void Button(const wchar_t* label, float x, bool selected) {
        brush->SetColor(D2D1::ColorF(selected ? 0x27779F : 0x263D51));
        target->FillRectangle(D2D1::RectF(x,381,x+238,447),brush.Get());
        if (selected) {
            brush->SetColor(D2D1::ColorF(0xB8E8FF));
            target->DrawRectangle(D2D1::RectF(x+1,382,x+237,446),brush.Get(),3);
        }
        Text(label,x+20,396,x+227,440,0xFFFFFF,body.Get());
    }
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> canvas;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1Bitmap> preview;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<IDWriteTextFormat> heading,body;
    std::vector<unsigned char> pixels;
};
} // namespace nexiagl
