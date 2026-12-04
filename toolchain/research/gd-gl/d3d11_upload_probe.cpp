// Exercise the same bounded RGBA uploader used by the CoreWindow host.
// Optional argument: the genuine bottom-origin 16x16 RGBA image from the Mesa shader probe.
#include "presentation/rgba_upload.h"
#include <wrl/client.h>
#include <array>
#include <vector>
#include <cstring>
#include <cstdio>
#include <fstream>
using Microsoft::WRL::ComPtr;

struct Device {
    ComPtr<ID3D11Device> gpu;
    ComPtr<ID3D11DeviceContext> ctx;
    bool Initialize() {
        auto create = [&](D3D_DRIVER_TYPE type) {
            return D3D11CreateDevice(nullptr,type,nullptr,0,nullptr,0,D3D11_SDK_VERSION,
                &gpu,nullptr,&ctx);
        };
        return SUCCEEDED(create(D3D_DRIVER_TYPE_HARDWARE)) || SUCCEEDED(create(D3D_DRIVER_TYPE_WARP));
    }
    ComPtr<ID3D11Texture2D> texture(UINT w, UINT h, DXGI_FORMAT format, bool read = false) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width=w; d.Height=h; d.ArraySize=d.MipLevels=d.SampleDesc.Count=1; d.Format=format;
        d.Usage=read ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
        d.BindFlags=read ? 0 : D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        d.CPUAccessFlags=read ? D3D11_CPU_ACCESS_READ : 0;
        ComPtr<ID3D11Texture2D> tex;
        if (FAILED(gpu->CreateTexture2D(&d,nullptr,&tex))) return {};
        return tex;
    }
};

static bool gpuMatches(Device& dev, nexiagl::Uploader& upload, nexiagl::Frame f,
                       UINT w, UINT h, const std::vector<unsigned char>& expected) {
    auto guest = dev.texture(w,h,DXGI_FORMAT_R8G8B8A8_TYPELESS);
    auto output = dev.texture(w,h,DXGI_FORMAT_R8G8B8A8_UNORM);
    auto readback = dev.texture(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    if (!guest || !output || !readback || expected.size()!=size_t(w)*h*4 ||
        FAILED(upload.Upload(dev.ctx.Get(),guest.Get(),f))) return false;
    dev.ctx->CopyResource(output.Get(),guest.Get());
    dev.ctx->CopyResource(readback.Get(),output.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    if (FAILED(dev.ctx->Map(readback.Get(),0,D3D11_MAP_READ,0,&map))) return false;
    bool ok = map.RowPitch >= w*4;
    for (UINT y=0;ok && y<h;++y) {
        const auto* row = static_cast<const unsigned char*>(map.pData) + size_t(y)*map.RowPitch;
        ok = std::memcmp(row,expected.data()+size_t(y)*w*4,w*4)==0;
    }
    dev.ctx->Unmap(readback.Get(),0);
    return ok;
}

int main(int argc,char** argv) {
    Device dev;
    if (!dev.Initialize()) return 1;
    nexiagl::Uploader upload;
    // Padding and unique alpha detect missing stride, channel swizzles and alpha replacement.
    constexpr UINT w=5,h=3,pitch=23;
    std::array<unsigned char,pitch*h> padded;
    padded.fill(0xee);
    std::vector<unsigned char> expected(w*h*4);
    for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x) {
        std::array<unsigned char,4> pixel{static_cast<unsigned char>(x*37),static_cast<unsigned char>(y*59),
            static_cast<unsigned char>(x+y),static_cast<unsigned char>(170+x*3+y)};
        std::memcpy(padded.data()+pitch*y+4*x,pixel.data(),4);
        std::memcpy(expected.data()+4*(y*w+x),pixel.data(),4);
    }
    nexiagl::Frame frame{padded.data(),padded.size()-3,w,h,pitch,NEXIA_GL_TOP_DOWN};
    if (!gpuMatches(dev,upload,frame,w,h,expected)) return 2;
    frame.origin=NEXIA_GL_BOTTOM_UP;
    std::vector<unsigned char> flipped(expected.size());
    for (UINT y=0;y<h;++y) std::memcpy(flipped.data()+y*w*4,expected.data()+(h-1-y)*w*4,w*4);
    if (!gpuMatches(dev,upload,frame,w,h,flipped)) return 3;

    // Independent known layouts. 5x3 into 7x7 => 7x4 with one black row above,
    // two below. 5x3 into 9x3 => two black columns on each side.
    const std::array<unsigned,7> xs{0,1,1,2,3,3,4};
    const std::array<unsigned,4> ys{0,1,1,2};
    std::vector<unsigned char> fitted(7*7*4);
    for (size_t a=3;a<fitted.size();a+=4) fitted[a]=255;
    for (UINT y=0;y<ys.size();++y) for (UINT x=0;x<xs.size();++x)
        std::memcpy(fitted.data()+4*((y+1)*7+x),flipped.data()+4*(ys[y]*w+xs[x]),4);
    if (!gpuMatches(dev,upload,frame,7,7,fitted)) return 4;
    fitted.assign(9*3*4,0);
    for (size_t a=3;a<fitted.size();a+=4) fitted[a]=255;
    for (UINT y=0;y<3;++y) std::memcpy(fitted.data()+4*(9*y+2),flipped.data()+4*w*y,w*4);
    if (!gpuMatches(dev,upload,frame,9,3,fitted)) return 5;

    auto target = dev.texture(w,h,DXGI_FORMAT_R8G8B8A8_UNORM);
    auto reject = [&](nexiagl::Frame f) {return upload.Upload(dev.ctx.Get(),target.Get(),f)==E_INVALIDARG;};
    auto bad=frame; bad.bytes--; if (!reject(bad)) return 6;
    bad=frame; bad.stride=UINT32_MAX; if (!reject(bad)) return 7;
    bad=frame; bad.data=nullptr; if (!reject(bad)) return 8;
    bad=frame; bad.width=4097; if (!reject(bad)) return 9;
    bad=frame; bad.height=0; if (!reject(bad)) return 10;
    bad=frame; bad.stride=w*4-1; if (!reject(bad)) return 11;
    auto bgra=dev.texture(w,h,DXGI_FORMAT_B8G8R8A8_UNORM);
    if (!bgra || upload.Upload(dev.ctx.Get(),bgra.Get(),frame)!=E_INVALIDARG) return 12;
    if (argc==2) {
        std::vector<unsigned char> actual(16*16*4), top(actual.size());
        std::ifstream file(argv[1],std::ios::binary);
        if (!file.read(reinterpret_cast<char*>(actual.data()),actual.size()) || file.peek()!=EOF) return 13;
        for (UINT y=0;y<16;++y) std::memcpy(top.data()+y*64,actual.data()+(15-y)*64,64);
        if (!gpuMatches(dev,upload,{actual.data(),actual.size(),16,16,64,NEXIA_GL_BOTTOM_UP},16,16,top)) return 14;
        std::puts("D3D11: 256/256 Mesa input pixels matched after GPU copy/readback.");
    } else if (argc!=1) return 15;
    std::puts("D3D11: top/bottom, padded stride, odd dimensions, two aspect-fit viewports and invalid RGBA inputs passed.");
}
