// One SDK-compiled cs_6_0 kernel on the presenter's direct queue. Call only
// after the OpenGL qualification has written its independent receipt.
#pragma once
#include <d3d12.h>
#include <wrl.h>

namespace nexiagl {
namespace dxil {
using Microsoft::WRL::ComPtr;
inline constexpr GUID inFlightKey{0x13225071, 0x4ecd, 0x4075, {0x96, 0x17, 0x12, 0x69, 0x53, 0xcd, 0xda, 0x85}};

// D3D12 permits destruction only after GPU completion. The queue retains this
// single marker until the fence completes, or until queue teardown on timeout.
struct Submission final : Microsoft::WRL::RuntimeClass<
        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IUnknown> {
    ComPtr<ID3D12RootSignature> signature;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> commands;
    ComPtr<ID3D12Resource> output, readback;
    ComPtr<ID3D12Fence> fence;
    HANDLE event{};
    ~Submission() { if (event) CloseHandle(event); }
};

inline HRESULT createWord(ID3D12Device* device, bool readback, ID3D12Resource** resource) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = readback ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = sizeof(UINT);
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = readback ? D3D12_RESOURCE_FLAG_NONE : D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const auto state = readback ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                           IID_PPV_ARGS(resource));
}
} // namespace dxil

// The caller owns queue serialization. A run that times out holds at most one
// submission per queue, and a repeat call is declined until queue teardown.
inline const char* CheckDxilMarker(ID3D12Device* device, ID3D12CommandQueue* queue,
                                   const void* bytes, SIZE_T byteCount,
                                   void (*onStage)(void*, const char*) = nullptr, void* user = nullptr) {
    auto stage = [&](const char* name) { if (onStage) onStage(user, name); };
    using namespace dxil;
    if (!device || !queue || !bytes || !byteCount || byteCount > 65536 ||
        queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return "invalid-input";
    stage("check-inflight");
    UINT inFlightSize = 0;
    if (queue->GetPrivateData(inFlightKey, &inFlightSize, nullptr) != DXGI_ERROR_NOT_FOUND)
        return "already-submitted";
    auto s = Microsoft::WRL::Make<Submission>();
    if (!s) return "allocation";
    stage("root-signature");
    if (FAILED(device->CreateRootSignature(0, bytes, byteCount, IID_PPV_ARGS(&s->signature))))
        return "root-signature";
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = s->signature.Get();
    desc.CS = {bytes, byteCount};
    stage("pipeline");
    if (FAILED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&s->pipeline))))
        return "pipeline-refused";
    stage("buffers");
    if (FAILED(createWord(device, false, &s->output)) ||
        FAILED(createWord(device, true, &s->readback))) return "buffers";
    stage("command-list");
    if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s->allocator))) ||
        FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s->allocator.Get(),
                                         s->pipeline.Get(), IID_PPV_ARGS(&s->commands)))) return "commands";

    auto* list = s->commands.Get();
    list->SetComputeRootSignature(s->signature.Get());
    list->SetComputeRootUnorderedAccessView(0, s->output->GetGPUVirtualAddress());
    list->Dispatch(1, 1, 1);
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = s->output.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &barrier);
    list->CopyBufferRegion(s->readback.Get(), 0, s->output.Get(), 0, sizeof(UINT));
    stage("fence");
    if (FAILED(list->Close()) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE,
                                                             IID_PPV_ARGS(&s->fence)))) return "fence";
    s->event = CreateEventExW(nullptr, nullptr, 0, EVENT_MODIFY_STATE | SYNCHRONIZE);
    stage("fence-event");
    if (!s->event || FAILED(s->fence->SetEventOnCompletion(1, s->event))) return "fence-event";
    if (FAILED(queue->SetPrivateDataInterface(inFlightKey, s.Get()))) return "retain-resources";
    ID3D12CommandList* lists[]{list};
    stage("submit");
    queue->ExecuteCommandLists(1, lists);
    stage("signal");
    if (FAILED(queue->Signal(s->fence.Get(), 1))) return "signal";
    stage("wait-fence");
    if (WaitForSingleObjectEx(s->event, 1000, FALSE) != WAIT_OBJECT_0) return "timeout";
    const UINT64 complete = s->fence->GetCompletedValue();
    if (complete == UINT64_MAX || FAILED(device->GetDeviceRemovedReason())) return "device-removed";
    if (complete != 1) return "incomplete";
    queue->SetPrivateData(inFlightKey, 0, nullptr);
    const D3D12_RANGE range{0, sizeof(UINT)};
    void* mapped{};
    stage("readback");
    if (FAILED(s->readback->Map(0, &range, &mapped))) return "map";
    const UINT observed = *static_cast<const UINT*>(mapped);
    const D3D12_RANGE noWrite{0, 0};
    s->readback->Unmap(0, &noWrite);
    return observed == 0x4e58474c ? "passed" : "wrong-value";
}
} // namespace nexiagl
