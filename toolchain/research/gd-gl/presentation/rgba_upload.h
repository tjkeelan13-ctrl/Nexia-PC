// Upload a synchronous guest RGBA8 surface to a host-owned, single-sample D3D11 target.
// Call with the immediate context serialized by the host; keep one uploader per presenter.
#pragma once
#include <d3d11.h>
#include <stdint.h>
#include <string.h>
#include "../provider/nexia_gl_drawable.h"

namespace nexiagl {
struct Frame {
    const unsigned char* data;
    size_t bytes;
    uint32_t width, height, stride;
    NexiaGlRowOrigin origin;
};
constexpr unsigned maxEdge = 4096;

class Uploader {
    unsigned char* scratch = nullptr;
    size_t capacity = 0;
public:
    Uploader() = default;
    Uploader(const Uploader&) = delete;
    Uploader& operator=(const Uploader&) = delete;
    ~Uploader() { if (scratch) HeapFree(GetProcessHeap(), 0, scratch); }
    HRESULT Upload(ID3D11DeviceContext* ctx, ID3D11Texture2D* target, const Frame& f) {
        if (!ctx || !target || !f.data || !f.width || !f.height ||
            f.width > maxEdge || f.height > maxEdge || f.stride < f.width * 4 ||
            (f.origin != NEXIA_GL_TOP_DOWN && f.origin != NEXIA_GL_BOTTOM_UP))
            return E_INVALIDARG;
        const uint64_t used = uint64_t(f.height - 1) * f.stride + f.width * 4;
        if (used > f.bytes || used > 128ull * 1024 * 1024) return E_INVALIDARG;
        D3D11_TEXTURE2D_DESC desc{};
        target->GetDesc(&desc);
        if (!desc.Width || !desc.Height || desc.Width > maxEdge || desc.Height > maxEdge ||
            desc.MipLevels != 1 || desc.ArraySize != 1 || desc.SampleDesc.Count != 1 ||
            desc.Usage != D3D11_USAGE_DEFAULT ||
            (desc.Format != DXGI_FORMAT_R8G8B8A8_TYPELESS && desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM))
            return E_INVALIDARG;
        ID3D11Device *device{}, *owner{};
        ctx->GetDevice(&device);
        target->GetDevice(&owner);
        bool same = device && device == owner;
        if (owner) owner->Release();
        if (!same) {
            if (device) device->Release();
            return E_INVALIDARG;
        }

        const bool sameExtent = desc.Width == f.width && desc.Height == f.height;
        const unsigned char* source = f.data;
        UINT pitch = f.stride;
        if (!sameExtent || f.origin == NEXIA_GL_BOTTOM_UP) {
            pitch = desc.Width * 4;
            const size_t needed = size_t(pitch) * desc.Height;
            if (needed > capacity) {
                void* memory = scratch ? HeapReAlloc(GetProcessHeap(), 0, scratch, needed)
                                       : HeapAlloc(GetProcessHeap(), 0, needed);
                if (!memory) { device->Release(); return E_OUTOFMEMORY; }
                scratch = static_cast<unsigned char*>(memory);
                capacity = needed;
            }

            // Integer aspect fit. The odd spare pixel goes on the bottom/right.
            UINT w = desc.Width, h = desc.Height;
            if (uint64_t(w) * f.height > uint64_t(h) * f.width)
                w = h * f.width / f.height;
            else
                h = w * f.height / f.width;
            if (!w) w = 1;
            if (!h) h = 1;
            const UINT x0 = (desc.Width - w) / 2, y0 = (desc.Height - h) / 2;
            // Only rows/columns outside the viewport are letterbox bars.
            uint16_t sourceX[maxEdge];
            if (w != f.width)
                for (UINT x = 0; x < w; ++x)
                    sourceX[x] = static_cast<uint16_t>((2 * x + 1) * f.width / (2 * w));
            for (UINT y = 0; y < desc.Height; ++y) {
                auto* row = scratch + size_t(y) * pitch;
                if (y < y0 || y >= y0 + h) { Black(row, desc.Width); continue; }
                UINT sy = (2 * (y - y0) + 1) * f.height / (2 * h);
                if (f.origin == NEXIA_GL_BOTTOM_UP) sy = f.height - 1 - sy;
                const auto* src = f.data + size_t(sy) * f.stride;
                Black(row, x0);
                auto* dst = row + x0 * 4;
                if (w == f.width) memcpy(dst, src, w * 4);
                else for (UINT x = 0; x < w; ++x) memcpy(dst + 4*x, src + 4*sourceX[x], 4);
                Black(dst + 4*w, desc.Width - w - x0);
            }
            source = scratch;
        }
        ctx->UpdateSubresource(target, 0, nullptr, source, pitch, 0);
        HRESULT hr = device->GetDeviceRemovedReason();
        device->Release();
        return hr;
    }
private:
    static void Black(unsigned char* p, UINT count) {
        const unsigned char opaqueBlack[4] = {0, 0, 0, 255};
        for (UINT i = 0; i < count; ++i) memcpy(p + size_t(i) * 4, opaqueBlack, 4);
    }
};
}
