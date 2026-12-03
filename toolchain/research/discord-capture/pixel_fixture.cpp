// Create only synthetic D3D11 textures. The runner inserts the production
// screenshot function into this isolated temporary build directory.
#include <windows.h>
#include <d3d11.h>
#include <winrt/base.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

using winrt::com_ptr;
namespace fs = std::filesystem;

static std::wstring kLocalState;
static volatile LONG64 g_gprPresents = 0;
static struct {
    com_ptr<ID3D11Device> d11;
    com_ptr<ID3D11DeviceContext> d11ctx;
} g_gfx;
static void Diag(const std::string& message) { std::puts(message.c_str()); }
#include "snapshot_under_test.inc"

constexpr unsigned Width = 960, Height = 540;
constexpr unsigned BmpWidth = 480, BmpHeight = 270;
struct Color { unsigned char r, g, b; };

static Color Pattern(unsigned x, unsigned y, unsigned frame)
{
    return {static_cast<unsigned char>(x / 11 + y / 19 + frame * 13),
            static_cast<unsigned char>(x / 31 + y / 9 + frame * 29),
            static_cast<unsigned char>(x / 23 + y / 17 + frame * 46)};
}

static void Check(bool condition, const char* description)
{
    if (!condition) throw std::runtime_error(description);
}

static com_ptr<ID3D11Texture2D> MakeTexture(DXGI_FORMAT format, unsigned frame)
{
    const bool bgra = format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    std::vector<unsigned char> pixels(Width * Height * 4);
    for (unsigned y = 0; y < Height; ++y) {
        for (unsigned x = 0; x < Width; ++x) {
            const size_t i = (y * Width + x) * 4;
            const auto color = Pattern(x, y, frame);
            pixels[i] = bgra ? color.b : color.r;
            pixels[i + 1] = color.g;
            pixels[i + 2] = bgra ? color.r : color.b;
            pixels[i + 3] = 255;
        }
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = Width;
    desc.Height = Height;
    desc.Format = format;
    desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    const D3D11_SUBRESOURCE_DATA data{pixels.data(), Width * 4, 0};
    com_ptr<ID3D11Texture2D> texture;
    Check(SUCCEEDED(g_gfx.d11->CreateTexture2D(&desc, &data, texture.put())), "could not create a synthetic D3D11 texture");
    return texture;
}

static void CheckBitmap(const fs::path& path, unsigned frame)
{
    Check(fs::file_size(path) == 54 + BmpWidth * BmpHeight * 3, "unexpected BMP size");
    std::ifstream stream(path, std::ios::binary);
    const std::vector<unsigned char> bmp{std::istreambuf_iterator<char>(stream), {}};
    const auto field = [&](size_t offset) {
        uint32_t v;
        std::memcpy(&v, bmp.data() + offset, sizeof(v));
        return v;
    };
    Check(bmp.size() == 54 + BmpWidth * BmpHeight * 3 && bmp[0] == 'B' && bmp[1] == 'M' &&
          field(10) == 54 && field(18) == BmpWidth && field(22) == BmpHeight && bmp[28] == 24,
          "unexpected BMP header");
    for (unsigned y = 0; y < BmpHeight; ++y) {
        for (unsigned x = 0; x < BmpWidth; ++x) {
            const size_t i = 54 + (y * BmpWidth + x) * 3;
            const auto color = Pattern(x * 2, (BmpHeight - 1 - y) * 2, frame);
            if (bmp[i] != color.b || bmp[i + 1] != color.g || bmp[i + 2] != color.r)
                throw std::runtime_error("pixel mismatch at BMP row " + std::to_string(y) +
                                         ", column " + std::to_string(x) + ", frame " + std::to_string(frame));
        }
    }
}

int main()
{
    try {
        auto device = [](D3D_DRIVER_TYPE driver) {
            return D3D11CreateDevice(nullptr, driver, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                     g_gfx.d11.put(), nullptr, g_gfx.d11ctx.put());
        };
        if (FAILED(device(D3D_DRIVER_TYPE_HARDWARE)) && FAILED(device(D3D_DRIVER_TYPE_WARP))) {
            std::puts("No D3D11 hardware or WARP device available. Pixel test skipped.");
            return 77;
        }
        const fs::path directory = L"local-state";
        Check(fs::create_directory(directory), "expected a new result directory");
        kLocalState = directory.wstring() + L"\\";
        const auto request = directory / L"gh_snap.txt";
        const auto bmp = directory / L"gh_snap.bmp";
        const DXGI_FORMAT formats[] = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM,
            DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_R10G10B10A2_UNORM};
        for (unsigned frame = 0; frame < std::size(formats); ++frame) {
            const auto texture = MakeTexture(formats[frame], frame);
            Check(std::ofstream(request).good(), "could not write the local snapshot request");
            if (frame) Sleep(1100); // the production hook checks the request once per second
            GhSnapMaybe(texture.get());
            Check(!fs::exists(request), "snapshot request was not consumed");
            if (formats[frame] == DXGI_FORMAT_R10G10B10A2_UNORM) {
                Check(!fs::exists(bmp), "unexpected 10-bit output");
            } else {
                CheckBitmap(bmp, frame);
                Check(fs::remove(bmp), "could not clear the previous snapshot");
            }
        }
        std::puts("PASS: 518400 synthetic D3D11 screenshot pixels matched. RGB10 produced no BMP.");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
