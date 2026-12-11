// Xbox/Windows media decoding stays in the platform player. Frame callbacks
// only publish flags. The UI thread owns the D2D bitmap and copies at most one
// latest video frame before each draw. No media bytes are written by the app.
#pragma once
#include "gh_trailer_playback.h"
#include <winrt/windows.media.core.h>
#include <winrt/windows.media.playback.h>
#include <winrt/windows.graphics.directx.direct3d11.h>

namespace ghstore {
class Movie {
    struct Events { std::atomic<bool> frame{}, failed{}, ended{}; };
    std::shared_ptr<Events> events = std::make_shared<Events>();
    winrt::Windows::Media::Playback::MediaPlayer player{nullptr};
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DSurface surface{nullptr};
    com_ptr<ID2D1Bitmap1> bitmap;
    uint32_t sourceW = 0, sourceH = 0;
    ULONGLONG opened = GetTickCount64();
    bool painted = false;
    ghtrailer::Clock clock;
    ULONGLONG nextClockRead = 0;
    bool finalClockRead = false;
    bool seekable = false;

    using PlaybackSession = winrt::Windows::Media::Playback::MediaPlaybackSession;
    static ghtrailer::SeekWindow SeekWindowAt(const PlaybackSession& session, int64_t position, int64_t duration) {
        if (position < 0 || !session.CanSeek()) return {};
        // Adaptive video can have a moving seek window or gaps, even when
        // NaturalDuration is unknown. Stay inside the range being watched.
        try {
            const auto ranges = session.GetSeekableRanges();
            if (ranges) return ghtrailer::WindowAt(ranges, position, duration);
        } catch (const winrt::hresult_error& error) {
            // Older media sessions expose only CanSeek and NaturalDuration.
            if (error.code() != E_NOINTERFACE && error.code() != E_NOTIMPL) return {};
        }
        return {0, duration};
    }

    void UpdateClock(ULONGLONG now) {
        const bool ended = Ended();
        if (finalClockRead || (!ended && now < nextClockRead)) return;
        nextClockRead = now + 250;
        int64_t position = -1, duration = 0;
        seekable = false;
        try {
            const auto session = player.PlaybackSession();
            // Some streams provide a position before they publish a duration.
            try { position = session.Position().count(); } catch (...) {}
            try { duration = session.NaturalDuration().count(); } catch (...) {}
            if (!ended) seekable = SeekWindowAt(session, position, duration).Valid();
        } catch (...) {}
        clock.Observe(position, duration, ended);
        finalClockRead = ended;
    }
    void Close() {
        if (player) try { player.Close(); } catch (...) {}
        player = nullptr;
    }
public:
    bool paused = false;
    explicit Movie(const std::string& url)
    {
        try {
            player = winrt::Windows::Media::Playback::MediaPlayer();
            player.IsVideoFrameServerEnabled(true);
            player.VideoFrameAvailable([e=events](auto&&, auto&&) { e->frame.store(true); });
            player.MediaFailed([e=events](auto&&, auto&&) { e->failed.store(true); });
            player.MediaEnded([e=events](auto&&, auto&&) { e->ended.store(true); });
            auto uri = winrt::Windows::Foundation::Uri(GhUtf8ToW(url));
            player.Source(winrt::Windows::Media::Core::MediaSource::CreateFromUri(uri));
            player.Play();
        } catch (...) { events->failed = true; }
    }
    ~Movie() { Close(); }
    Movie(const Movie&) = delete;
    Movie& operator=(const Movie&) = delete;
    bool Failed() const { return events->failed; }
    bool Ended() const { return events->ended; }
    bool CanSkip() const { return seekable && !Failed() && !Ended(); }
    void Skip(int direction)
    {
        if (!player || !CanSkip()) return;
        nextClockRead = 0;
        try {
            auto session = player.PlaybackSession();
            const auto position = session.Position().count();
            int64_t duration = 0;
            try { duration = session.NaturalDuration().count(); } catch (...) {}
            const auto window = SeekWindowAt(session, position, duration);
            ghtrailer::Skip(session, window, position, direction);
        } catch (...) {
            // A stream can stop accepting seeks as its playlist changes.
            seekable = false;
        }
    }
    void Toggle()
    {
        if (!player || Failed()) return;
        try {
            if (paused) player.Play(); else player.Pause();
            paused = !paused;
            if (!painted) opened = GetTickCount64();
        } catch (...) { events->failed = true; }
    }
    void Update()
    {
        const auto now = GetTickCount64();
        if (!painted && !paused && now - opened > 25000) events->failed = true;
        if (Failed()) { Close(); return; }
        UpdateClock(now);
        if (Ended()) return;
        if (!events->frame.exchange(false)) return;
        try {
            const auto session = player.PlaybackSession();
            const uint32_t width = session.NaturalVideoWidth(), height = session.NaturalVideoHeight();
            if (!width || !height) return;
            if (width != sourceW || height != sourceH) {
                const double scale = (std::min)({1.0, 1280.0 / width, 720.0 / height});
                D3D11_TEXTURE2D_DESC desc{};
                desc.Width = (std::max)(1u, static_cast<UINT>(width * scale));
                desc.Height = (std::max)(1u, static_cast<UINT>(height * scale));
                desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
                desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                com_ptr<ID3D11Texture2D> texture;
                winrt::check_hresult(g_gfx.d11->CreateTexture2D(&desc, nullptr, texture.put()));
                const auto dxgi = texture.as<IDXGISurface>();
                // Resolve the UWP interop export only when a trailer is requested.
                // An Xbox image without it must still be able to start the launcher.
                using WrapSurface = HRESULT(WINAPI*)(IDXGISurface*, void**);
                const auto wrap = reinterpret_cast<WrapSurface>(GetProcAddress(
                    GetModuleHandleW(L"d3d11.dll"), "CreateDirect3D11SurfaceFromDXGISurface"));
                if (!wrap) { events->failed = true; return; }
                com_ptr<::IUnknown> inspectable;
                winrt::check_hresult(wrap(dxgi.get(), inspectable.put_void()));
                surface = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DSurface>();
                bitmap = nullptr;
                const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                    D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_IGNORE));
                winrt::check_hresult(g_lui.dc->CreateBitmapFromDxgiSurface(dxgi.get(), &props, bitmap.put()));
                sourceW = width; sourceH = height;
            }
            player.CopyFrameToVideoSurface(surface);
            painted = true;
        } catch (...) { events->failed = true; }
    }
    void Draw(const D2D1_RECT_F& box)
    {
        if (!painted || !bitmap || Failed()) return;
        const float factor = (std::min)(GhUiW(box)/sourceW, GhUiH(box)/sourceH);
        const float w = sourceW * factor, h = sourceH * factor;
        const float x = (box.left + box.right - w) / 2, y = (box.top + box.bottom - h) / 2;
        g_lui.dc->DrawBitmap(bitmap.get(), D2D1::RectF(x, y, x + w, y + h));
    }
    bool HasFrame() const { return painted; }
    bool FramePending() const { return events->frame && !Ended() && !Failed(); }
    const std::wstring& ClockLabel() const { return clock.Label(); }
};
}
