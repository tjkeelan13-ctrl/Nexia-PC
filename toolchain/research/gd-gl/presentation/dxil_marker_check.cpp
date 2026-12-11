// Desktop fixture for the optional hardware test. Build the generated header
// from dxil_marker.hlsl using the Windows SDK dxc command in dxil_marker.md.
#include <cstdio>
#include <cstring>
#include <dxgi1_4.h>
#include "dxil_marker.h"
#include "dxil_marker_bytes.h"

int main() {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D12Device> device;
    HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
    if (FAILED(hr)) {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr)) hr = factory->EnumWarpAdapter(IID_PPV_ARGS(&warp));
        if (SUCCEEDED(hr)) hr = D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
    }
    if (FAILED(hr)) { std::printf("D3D12 device: %08lx\n", hr); return 1; }
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC desc{};
    desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    hr = device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue));
    if (FAILED(hr)) { std::printf("Direct queue: %08lx\n", hr); return 2; }
    auto run = [&](const void* blob, SIZE_T length) {
        return nexiagl::CheckDxilMarker(device.Get(), queue.Get(), blob, length);
    };
    if (std::strcmp(run(nullptr, 0), "invalid-input")) return 3;
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        const char* result = run(nexiaDxilMarker, sizeof nexiaDxilMarker);
        if (std::strcmp(result, "passed")) { std::printf("DXIL marker: %s\n", result); return 4; }
    }
    std::puts("Two SM 6.0 dispatches each returned the expected 0x4e58474c marker.");

    // Delay the queue deliberately to exercise timeout ownership and backpressure.
    ComPtr<ID3D12Fence> gate, drained;
    if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))) ||
        FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&drained)))) return 5;
    if (FAILED(queue->Wait(gate.Get(), 1))) return 6;
    const char* slow = run(nexiaDxilMarker, sizeof nexiaDxilMarker);
    const char* repeat = run(nexiaDxilMarker, sizeof nexiaDxilMarker);
    if (FAILED(gate->Signal(1)) || FAILED(queue->Signal(drained.Get(), 1))) return 7;
    HANDLE done = CreateEventExW(nullptr, nullptr, 0, EVENT_MODIFY_STATE | SYNCHRONIZE);
    if (!done) return 8;
    const bool completed = SUCCEEDED(drained->SetEventOnCompletion(1, done)) &&
                           WaitForSingleObjectEx(done, 3000, FALSE) == WAIT_OBJECT_0 &&
                           drained->GetCompletedValue() == 1;
    CloseHandle(done);
    if (!completed || std::strcmp(slow, "timeout") || std::strcmp(repeat, "already-submitted")) {
        std::printf("Delayed marker=%s, repeat=%s, drained=%d\n", slow, repeat, completed);
        return 9;
    }
    std::puts("A delayed queue timed out, rejected a second test, then drained safely.");
}
