// Standalone research presenter for a CoreWindow without an existing swapchain.
// The launcher owns its swapchain. Its integration must use Uploader on its guest
// render target and return the result of the launcher's own Present.
#pragma once
#include "rgba_upload.h"
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

namespace nexiagl {
class CoreWindowPresenter {
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    ComPtr<ID3D12Device> device12;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D11Device> device11;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11On12Device> interop;
    ComPtr<IDXGISwapChain3> chain;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11Resource> backbuffers[2];
    ComPtr<ID3D12Fence> fence;
    HANDLE drainEvent = nullptr;
    Uploader uploader;
    HRESULT last = E_UNEXPECTED;
    bool ready = false;
    // These describe the D3D presenter. Mesa softpipe itself runs on the CPU.
    const char* adapterType = "unknown";
    const char* shaderModel = "unavailable";
public:
    CoreWindowPresenter() = default;
    CoreWindowPresenter(const CoreWindowPresenter&) = delete;
    CoreWindowPresenter& operator=(const CoreWindowPresenter&) = delete;
    ~CoreWindowPresenter() {
        if (drainEvent && ready && SUCCEEDED(queue->Signal(fence.Get(), 1)) &&
            SUCCEEDED(fence->SetEventOnCompletion(1, drainEvent))) {
            WaitForSingleObjectEx(drainEvent, 5000, FALSE);
        }
        if (drainEvent) CloseHandle(drainEvent);
    }

    ID3D12Device* Device() const { return device12.Get(); }
    ID3D12CommandQueue* Queue() const { return queue.Get(); }
    HRESULT LastStatus() const { return last; }
    const char* AdapterType() const { return adapterType; }
    const char* ShaderModel() const { return shaderModel; }
    HRESULT Initialize(IUnknown* coreWindow, UINT width, UINT height) {
        if (device12 || !coreWindow || !width || !height || width > maxEdge || height > maxEdge)
            return last = E_INVALIDARG;
        last = SetUp(coreWindow, width, height);
        ready = last == S_OK;
        return last;
    }
    // Hosted screen QA compares the uploaded HUD with the actual D3D11
    // presentation source, including every text, preview and selection pixel.
    HRESULT CheckUploadedFrame(const unsigned char* expected, UINT width, UINT height) {
        D3D11_TEXTURE2D_DESC desc{};
        target->GetDesc(&desc);
        if (!expected || width != desc.Width || height != desc.Height) return E_INVALIDARG;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.BindFlags = desc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> readback;
        HRESULT hr = device11->CreateTexture2D(&desc, nullptr, &readback);
        if (FAILED(hr)) return hr;
        context->CopyResource(readback.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        hr = context->Map(readback.Get(),0,D3D11_MAP_READ,0,&data);
        if (FAILED(hr)) return hr;
        const auto* bytes = static_cast<const unsigned char*>(data.pData);
        for (UINT y = 0; y < height; ++y) {
            if (memcmp(bytes + size_t(y)*data.RowPitch, expected + size_t(y)*width*4, size_t(width)*4)) {
                hr = E_FAIL;
                break;
            }
        }
        context->Unmap(readback.Get(),0);
        return hr;
    }
    // Synchronous NexiaGlPresent callback. DXGI_STATUS_OCCLUDED and similar
    // positive status codes do not count as a presented frame.
    static int NEXIA_GL_CALL Submit(void* state, const unsigned char* rgba, size_t bytes,
            uint32_t width, uint32_t height, uint32_t pitch, NexiaGlRowOrigin origin) {
        auto* p = static_cast<CoreWindowPresenter*>(state);
        if (!p) return 0;
        if (!p->ready) { p->last = E_UNEXPECTED; return 0; }
        p->last = p->Draw({rgba, bytes, width, height, pitch, origin});
        return p->last == S_OK;
    }
private:
    HRESULT SetUp(IUnknown* window, UINT width, UINT height) {
        ComPtr<IDXGIFactory4> factory;
        HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        if (FAILED(hr)) return hr;
        hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device12));
        if (FAILED(hr)) {
            ComPtr<IDXGIAdapter> warp;
            hr = factory->EnumWarpAdapter(IID_PPV_ARGS(&warp));
            if (FAILED(hr)) return hr;
            hr = D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device12));
            if (FAILED(hr)) return hr;
        }
        ComPtr<IDXGIAdapter1> selected;
        DXGI_ADAPTER_DESC1 adapter{};
        if (SUCCEEDED(factory->EnumAdapterByLuid(device12->GetAdapterLuid(), IID_PPV_ARGS(&selected))) &&
            SUCCEEDED(selected->GetDesc1(&adapter)))
            adapterType = adapter.Flags & DXGI_ADAPTER_FLAG_SOFTWARE ? "software" : "hardware";
        // Request only the minimum needed by Mesa's D3D12 driver. A positive
        // result still needs a real shader compile and draw on the console.
        D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
        if (SUCCEEDED(device12->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof model))) {
            if (model.HighestShaderModel >= D3D_SHADER_MODEL_6_0) shaderModel = "6.0 or later";
            else if (model.HighestShaderModel == D3D_SHADER_MODEL_5_1) shaderModel = "5.1";
            else shaderModel = "below 5.1";
        }
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr = device12->CreateCommandQueue(&q, IID_PPV_ARGS(&queue));
        if (FAILED(hr)) return hr;
        hr = device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
        if (FAILED(hr)) return hr;
        drainEvent = CreateEventExW(nullptr, nullptr, 0, EVENT_MODIFY_STATE | SYNCHRONIZE);
        if (!drainEvent) return HRESULT_FROM_WIN32(GetLastError());
        IUnknown* queues[] = {queue.Get()};
        hr = D3D11On12CreateDevice(device12.Get(), D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                  queues, 1, 0, &device11, &context, nullptr);
        if (FAILED(hr)) return hr;
        hr = device11.As(&interop);
        if (FAILED(hr)) return hr;
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = width;
        sd.Height = height;
        sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferCount = 2;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.Scaling = DXGI_SCALING_STRETCH;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        ComPtr<IDXGISwapChain1> sc;
        hr = factory->CreateSwapChainForCoreWindow(queue.Get(), window, &sd, nullptr, &sc);
        if (FAILED(hr)) return hr;
        hr = sc.As(&chain);
        if (FAILED(hr)) return hr;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = width;
        td.Height = height;
        td.MipLevels = td.ArraySize = td.SampleDesc.Count = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        hr = device11->CreateTexture2D(&td, nullptr, &target);
        if (FAILED(hr)) return hr;
        for (UINT i = 0; i < sd.BufferCount; ++i) {
            ComPtr<ID3D12Resource> back;
            hr = chain->GetBuffer(i, IID_PPV_ARGS(&back));
            if (FAILED(hr)) return hr;
            D3D11_RESOURCE_FLAGS flags{};
            flags.BindFlags = D3D11_BIND_RENDER_TARGET;
            hr = interop->CreateWrappedResource(back.Get(), &flags, D3D12_RESOURCE_STATE_COPY_DEST,
                                                D3D12_RESOURCE_STATE_PRESENT, IID_PPV_ARGS(&backbuffers[i]));
            if (FAILED(hr)) return hr;
        }
        return S_OK;
    }
    HRESULT Draw(const Frame& frame) {
        HRESULT hr = uploader.Upload(context.Get(), target.Get(), frame);
        if (hr != S_OK) return hr;
        auto* back = backbuffers[chain->GetCurrentBackBufferIndex()].Get();
        interop->AcquireWrappedResources(&back, 1);
        context->CopyResource(back, target.Get());
        interop->ReleaseWrappedResources(&back, 1);
        context->Flush();
        hr = device12->GetDeviceRemovedReason();
        if (hr != S_OK) return hr;
        return chain->Present(1, 0);
    }
};
} // namespace nexiagl
