// Scale a software GL frame on the host GPU, before Nexia's full-resolution
// overlay and cursor. Keep uploads and command lists at the source resolution.
#pragma once
#include "rgba_upload.h"
#include <winrt/base.h>

namespace nexiagl {
class GpuScale {
    winrt::com_ptr<ID3D11Texture2D> source;
    winrt::com_ptr<ID3D11CommandList> commands;
    ID3D11Texture2D* destination = nullptr; // kept alive by the recorded RTV
    UINT width = 0, height = 0;
    Uploader upload;
    bool Prepare(ID3D11Device* device, ID3D11Texture2D* target, const D3D11_TEXTURE2D_DESC& output,
                 UINT w, UINT h) {
        using winrt::com_ptr;
        // Replaying the same list avoids saving and rebinding the guest's full
        // graphics state by hand. If deferred contexts are absent, use Upload.
        com_ptr<ID3D11DeviceContext> recorder;
        if (FAILED(device->CreateDeferredContext(0,recorder.put()))) return false;
        static const auto compiler = LoadLibraryW(L"d3dcompiler_47.dll");
        using Compile = HRESULT (WINAPI*)(LPCVOID,SIZE_T,LPCSTR,const void*,void*,LPCSTR,LPCSTR,
                                          UINT,UINT,ID3DBlob**,ID3DBlob**);
        static const auto compile = compiler ? (Compile)GetProcAddress(compiler,"D3DCompile") : nullptr;
        if (!compile) return false;
        // Keep pixel centers sharp, interpolate at the boundaries, and flip
        // GL's lower-left origin in the same pass. The texture is clamped.
        static constexpr char shader[] = R"(
            Texture2D frameTex : register(t0);
            SamplerState linearClamp : register(s0);
            struct Vertex {float4 p:SV_Position; float2 uv:TEXCOORD0;};
            Vertex vert(uint id:SV_VertexID) {
                Vertex o;
                float2 t=float2((id<<1)&2,id&2);
                o.p=float4(t*float2(2,-2)+float2(-1,1),0,1);
                o.uv=float2(t.x,1-t.y);
                return o;
            }
            float4 frag(Vertex i):SV_Target {
                uint w,h;
                frameTex.GetDimensions(w,h);
                float2 size=float2(w,h);
                float2 p=i.uv*size-0.5;
                float2 uv=(floor(p)+smoothstep(0.12,0.88,frac(p))+0.5)/size;
                return float4(frameTex.SampleLevel(linearClamp,uv,0).rgb,1);
            }
        )";
        com_ptr<ID3DBlob> vsCode,psCode;
        if (FAILED(compile(shader,sizeof(shader)-1,"NexiaScale",nullptr,nullptr,"vert","vs_5_0",0,0,vsCode.put(),nullptr)) ||
            FAILED(compile(shader,sizeof(shader)-1,"NexiaScale",nullptr,nullptr,"frag","ps_5_0",0,0,psCode.put(),nullptr))) return false;
        com_ptr<ID3D11VertexShader> vs;
        com_ptr<ID3D11PixelShader> ps;
        if (FAILED(device->CreateVertexShader(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),nullptr,vs.put())) ||
            FAILED(device->CreatePixelShader(psCode->GetBufferPointer(),psCode->GetBufferSize(),nullptr,ps.put()))) return false;
        D3D11_TEXTURE2D_DESC td{};
        td.Width=w; td.Height=h; td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        td.MipLevels=td.ArraySize=td.SampleDesc.Count=1;
        td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        com_ptr<ID3D11ShaderResourceView> srv;
        com_ptr<ID3D11RenderTargetView> rtv;
        D3D11_RENDER_TARGET_VIEW_DESC rd{};
        rd.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;
        rd.Format=td.Format;
        if (FAILED(device->CreateTexture2D(&td,nullptr,source.put())) ||
            FAILED(device->CreateShaderResourceView(source.get(),nullptr,srv.put())) ||
            FAILED(device->CreateRenderTargetView(target,&rd,rtv.put()))) return false;
        D3D11_SAMPLER_DESC sd{};
        sd.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc=D3D11_COMPARISON_NEVER;
        sd.MaxAnisotropy=1;
        com_ptr<ID3D11SamplerState> sampler;
        if (FAILED(device->CreateSamplerState(&sd,sampler.put()))) return false;
        ID3D11RenderTargetView* rt=rtv.get();
        ID3D11ShaderResourceView* tex=srv.get();
        ID3D11SamplerState* samp=sampler.get();
        D3D11_VIEWPORT vp{0,0,float(output.Width),float(output.Height),0,1};
        recorder->OMSetRenderTargets(1,&rt,nullptr);
        recorder->RSSetViewports(1,&vp);
        recorder->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        recorder->VSSetShader(vs.get(),nullptr,0);
        recorder->PSSetShader(ps.get(),nullptr,0);
        recorder->PSSetSamplers(0,1,&samp);
        recorder->PSSetShaderResources(0,1,&tex);
        recorder->Draw(3,0);
        if (FAILED(recorder->FinishCommandList(FALSE,commands.put()))) return false;
        destination=target;
        return true;
    }
public:
    bool Draw(ID3D11DeviceContext* context, ID3D11Texture2D* target, const Frame& f) {
        if (!context || !target || !f.width || !f.height || f.width>maxEdge || f.height>maxEdge ||
            f.origin!=NEXIA_GL_BOTTOM_UP) return false;
        D3D11_TEXTURE2D_DESC out{};
        target->GetDesc(&out);
        if (out.Width<=f.width || uint64_t(out.Width)*f.height!=uint64_t(out.Height)*f.width ||
            out.SampleDesc.Count!=1 || out.ArraySize!=1 || out.MipLevels!=1 ||
            !(out.BindFlags & D3D11_BIND_RENDER_TARGET) ||
            (out.Format!=DXGI_FORMAT_R8G8B8A8_TYPELESS && out.Format!=DXGI_FORMAT_R8G8B8A8_UNORM)) return false;
        if (width!=f.width || height!=f.height || (destination && destination!=target)) {
            destination=nullptr;
            commands=nullptr;
            source=nullptr;
            width=f.width;
            height=f.height;
            winrt::com_ptr<ID3D11Device> owner,device;
            target->GetDevice(owner.put());
            context->GetDevice(device.put());
            if (!device || owner.get()!=device.get() || !Prepare(device.get(),target,out,width,height)) return false;
        }
        if (!commands || destination!=target) return false;
        // The shader flips Y. Reuse all size/stride, extent and device checks
        // while uploading a tightly sized source, without a CPU expansion.
        auto raw=f;
        raw.origin=NEXIA_GL_TOP_DOWN;
        if (FAILED(upload.Upload(context,source.get(),raw))) return false;
        context->ExecuteCommandList(commands.get(),TRUE);
        return true;
    }
};
}
