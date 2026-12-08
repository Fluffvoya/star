#include "d3d12_runtime.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace {

using Microsoft::WRL::ComPtr;
using star::rhi::D3D12Runtime;

bool check(HRESULT result, std::string_view operation) {
    if (SUCCEEDED(result)) {
        return true;
    }
    std::fprintf(stderr, "%.*s failed (HRESULT 0x%08lx)\n", static_cast<int>(operation.size()), operation.data(),
                 static_cast<unsigned long>(result));
    return false;
}

bool copyAndReadBack(const D3D12Runtime &runtime) {
    constexpr std::array<std::uint32_t, 4> pattern{0x01020304U, 42U, 0xffffffffU, 0U};
    D3D12_RESOURCE_DESC buffer_desc{};
    buffer_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer_desc.Width = sizeof(pattern);
    buffer_desc.Height = 1;
    buffer_desc.DepthOrArraySize = 1;
    buffer_desc.MipLevels = 1;
    buffer_desc.SampleDesc.Count = 1;
    buffer_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    D3D12MA::ALLOCATION_DESC allocation_desc{};
    allocation_desc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
    ComPtr<D3D12MA::Allocation> upload;
    if (!check(runtime.allocator->CreateResource(&allocation_desc, &buffer_desc, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                 nullptr, upload.GetAddressOf(), IID_ID3D12Resource, nullptr),
               "Allocate upload buffer")) {
        return false;
    }
    allocation_desc.HeapType = D3D12_HEAP_TYPE_READBACK;
    ComPtr<D3D12MA::Allocation> readback;
    if (!check(runtime.allocator->CreateResource(&allocation_desc, &buffer_desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                 nullptr, readback.GetAddressOf(), IID_ID3D12Resource, nullptr),
               "Allocate readback buffer")) {
        return false;
    }
    allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<D3D12MA::Allocation> gpu_buffer;
    if (!check(runtime.allocator->CreateResource(&allocation_desc, &buffer_desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                 nullptr, gpu_buffer.GetAddressOf(), IID_ID3D12Resource, nullptr),
               "Allocate GPU buffer")) {
        return false;
    }

    void *mapped = nullptr;
    constexpr D3D12_RANGE no_bytes{0, 0};
    constexpr D3D12_RANGE pattern_bytes{0, sizeof(pattern)};
    if (!check(upload->GetResource()->Map(0, &no_bytes, &mapped), "Map upload buffer")) {
        return false;
    }
    std::memcpy(mapped, pattern.data(), sizeof(pattern));
    upload->GetResource()->Unmap(0, &pattern_bytes);

    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> commands;
    ComPtr<ID3D12Fence> fence;
    if (!check(runtime.device->CreateCommandQueue(&queue_desc, IID_ID3D12CommandQueue,
                                                  reinterpret_cast<void **>(queue.GetAddressOf())),
               "Create command queue") ||
        !check(runtime.device->CreateCommandAllocator(queue_desc.Type, IID_ID3D12CommandAllocator,
                                                      reinterpret_cast<void **>(allocator.GetAddressOf())),
               "Create command allocator") ||
        !check(runtime.device->CreateCommandList(0, queue_desc.Type, allocator.Get(), nullptr,
                                                 IID_ID3D12GraphicsCommandList,
                                                 reinterpret_cast<void **>(commands.GetAddressOf())),
               "Create command list") ||
        !check(runtime.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence,
                                           reinterpret_cast<void **>(fence.GetAddressOf())),
               "Create fence")) {
        return false;
    }
    commands->CopyBufferRegion(gpu_buffer->GetResource(), 0, upload->GetResource(), 0, sizeof(pattern));
    if (runtime.enhanced_barriers) {
        ComPtr<ID3D12GraphicsCommandList7> enhanced_commands;
        if (!check(commands->QueryInterface(IID_ID3D12GraphicsCommandList7,
                                            reinterpret_cast<void **>(enhanced_commands.GetAddressOf())),
                   "Get Enhanced Barriers command list")) {
            return false;
        }
        const D3D12_BUFFER_BARRIER barrier{D3D12_BARRIER_SYNC_COPY,
                                           D3D12_BARRIER_SYNC_COPY,
                                           D3D12_BARRIER_ACCESS_COPY_DEST,
                                           D3D12_BARRIER_ACCESS_COPY_SOURCE,
                                           gpu_buffer->GetResource(),
                                           0,
                                           UINT64_MAX};
        D3D12_BARRIER_GROUP group{};
        group.Type = D3D12_BARRIER_TYPE_BUFFER;
        group.NumBarriers = 1;
        group.pBufferBarriers = &barrier;
        enhanced_commands->Barrier(1, &group);
    } else {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {gpu_buffer->GetResource(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                              D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE};
        commands->ResourceBarrier(1, &barrier);
    }
    commands->CopyBufferRegion(readback->GetResource(), 0, gpu_buffer->GetResource(), 0, sizeof(pattern));
    if (!check(commands->Close(), "Close command list")) {
        return false;
    }

    ID3D12CommandList *lists[]{commands.Get()};
    queue->ExecuteCommandLists(1, lists);
    if (!check(queue->Signal(fence.Get(), 1), "Signal copy fence") ||
        !check(fence->SetEventOnCompletion(1, nullptr), "Wait for copy fence") ||
        !check(runtime.device->GetDeviceRemovedReason(), "Check device after copy") ||
        !check(readback->GetResource()->Map(0, &pattern_bytes, &mapped), "Map readback buffer")) {
        return false;
    }
    const bool matches = std::memcmp(mapped, pattern.data(), sizeof(pattern)) == 0;
    readback->GetResource()->Unmap(0, &no_bytes);
    if (!matches) {
        std::fputs("D3D12 readback did not match the upload data\n", stderr);
    }
    return matches;
}

} // namespace

int main(int argc, char **argv) {
    const std::string_view option = argc == 2 ? argv[1] : "";
    if (argc > 2 || (argc == 2 && option != "--validation" && option != "--gpu-validation")) {
        std::fputs("Usage: star-d3d12-device-smoke [--validation | --gpu-validation]\n", stderr);
        return 2;
    }
    const auto runtime = star::rhi::createD3D12Runtime(!option.empty(), option == "--gpu-validation");
    if (!runtime) {
        check(runtime.error().result, runtime.error().operation);
        return 1;
    }

    DXGI_ADAPTER_DESC1 adapter{};
    ComPtr<ID3D12DeviceConfiguration> configuration;
    if (!check(runtime->adapter->GetDesc1(&adapter), "Get adapter description") ||
        !check(runtime->device->QueryInterface(IID_ID3D12DeviceConfiguration,
                                               reinterpret_cast<void **>(configuration.GetAddressOf())),
               "Get D3D12 device configuration") ||
        !copyAndReadBack(*runtime)) {
        return 1;
    }
    D3D12_DEVICE_CONFIGURATION_DESC configuration_desc{};
#if defined(_MSC_VER)
    configuration_desc = configuration->GetDesc();
#else
    configuration->GetDesc(&configuration_desc);
#endif
    if (configuration_desc.SDKVersion != D3D12_SDK_VERSION) {
        std::fprintf(stderr, "D3D12 loaded SDK %u, expected %u\n", configuration_desc.SDKVersion,
                     static_cast<unsigned>(D3D12_SDK_VERSION));
        return 1;
    }
    const auto shader_model = static_cast<unsigned>(runtime->shader_model);
    std::printf("D3D12 %ls, Agility SDK %u, SM %u.%u, Enhanced Barriers %s, D3D12MA copy and readback passed\n",
                adapter.Description, configuration_desc.SDKVersion, shader_model >> 4U, shader_model & 0xfU,
                runtime->enhanced_barriers ? "used" : "unavailable (legacy transition used)");
    return 0;
}
