// Desktop D3D11 feasibility probe for the same-size RGBA copy in GfxPresent.
// cl /std:c++20 /EHsc d3d11_upload_probe.cpp /link d3d11.lib
// Optional input: the 16x16 bottom-origin RGBA8 image from the OSMesa shader probe.
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>

using Microsoft::WRL::ComPtr;
constexpr UINT width = 16, height = 16, rowBytes = 4 * width;
using Row = std::array<unsigned char, rowBytes>;
using Image = std::array<Row, height>;

static int failure(const char* where, HRESULT hr) {
    std::fprintf(stderr, "%s failed (0x%08lx)\n", where, static_cast<unsigned long>(hr));
    return 1;
}

int main(int argc, char** argv) {
    Image input{};
    if (argc == 2) {
        std::ifstream file(argv[1], std::ios::binary);
        if (!file.read(reinterpret_cast<char*>(input.data()), sizeof input) || file.peek() != EOF)
            return failure("Reading a 16x16 RGBA8 frame", E_INVALIDARG);
    } else if (argc == 1) {
        for (UINT y = 0; y < height; ++y)
            for (UINT x = 0; x < width; ++x) {
                auto* pixel = &input[y][4*x];
                pixel[0] = static_cast<unsigned char>(17*x);
                pixel[1] = static_cast<unsigned char>(17*y);
                pixel[2] = 91;
                pixel[3] = 255;
            }
    } else {
        return failure("Arguments", E_INVALIDARG);
    }

    // Flip bottom-origin rows once for D3D. Pad them so passing a tight pitch by
    // mistake fails readback even for the uniform-color regions of the GL fixture.
    constexpr UINT uploadPitch = rowBytes + 12;
    std::array<unsigned char, uploadPitch * height> topDown;
    topDown.fill(0xcd);
    for (UINT y = 0; y < height; ++y)
        std::memcpy(topDown.data() + y*uploadPitch, input[height-1-y].data(), rowBytes);

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    auto driver = D3D_DRIVER_TYPE_HARDWARE;
    auto create = [&] { return D3D11CreateDevice(nullptr, driver, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &device, nullptr, &ctx); };
    HRESULT hr = create();
    if (FAILED(hr)) {
        driver = D3D_DRIVER_TYPE_WARP;
        hr = create();
    }
    if (FAILED(hr)) return failure("D3D11CreateDevice", hr);

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> guest, output, readback;
    if (FAILED(hr = device->CreateTexture2D(&desc, nullptr, &guest))) return failure("Guest texture", hr);
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (FAILED(hr = device->CreateTexture2D(&desc, nullptr, &output))) return failure("Output texture", hr);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(hr = device->CreateTexture2D(&desc, nullptr, &readback))) return failure("Readback texture", hr);

    ctx->UpdateSubresource(guest.Get(), 0, nullptr, topDown.data(), uploadPitch, 0);
    ctx->CopyResource(output.Get(), guest.Get()); // GfxPresent's 11-on-12 copy for same-family textures
    ctx->CopyResource(readback.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(hr = ctx->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return failure("Map readback", hr);
    bool matches = mapped.RowPitch >= rowBytes;
    for (UINT y = 0; matches && y < height; ++y) {
        auto* row = static_cast<const unsigned char*>(mapped.pData) + y*mapped.RowPitch;
        matches = std::memcmp(row, input[height-1-y].data(), rowBytes) == 0;
    }
    ctx->Unmap(readback.Get(), 0);
    if (!matches) return failure("Pixel comparison", E_FAIL);
    std::printf("D3D11 %s: 256/256 RGBA8 pixels matched after row flip, padded upload and typeless-to-UNORM copy\n",
                driver == D3D_DRIVER_TYPE_WARP ? "WARP" : "adapter");
}
