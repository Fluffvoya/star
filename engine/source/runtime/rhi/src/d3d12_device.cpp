#include "rhi/d3d12.hpp"

#if defined(STAR_WITH_D3D12)

#include "core/core.hpp"
#include "d3d12_runtime.hpp"
#include "presentation_device.hpp"
#include "resource_pool.hpp"

#include <SDL3/SDL_video.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <directx/d3dx12.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <vector>

namespace star::rhi {
namespace {

using Microsoft::WRL::ComPtr;

const LogCategory k_log_category("RHI.D3D12", LogLevel::Info);
constexpr UINT k_image_count = 3;
constexpr UINT k_bindless_descriptors = 1'000'000;

template <typename T = void> using Result = std::expected<T, DeviceError>;
constexpr auto invalid = std::unexpected(DeviceError::InvalidDescriptor);
constexpr auto stale = std::unexpected(DeviceError::InvalidHandle);
constexpr auto unsupported = std::unexpected(DeviceError::Unsupported);

struct DescriptorHeap {
    ComPtr<ID3D12DescriptorHeap> heap;
    UINT stride = 0;

    HRESULT create(ID3D12Device *device, D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count) {
        const D3D12_DESCRIPTOR_HEAP_DESC desc{type, count, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        stride = device->GetDescriptorHandleIncrementSize(type);
        return device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap));
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(UINT index) const {
        return CD3DX12_CPU_DESCRIPTOR_HANDLE(heap->GetCPUDescriptorHandleForHeapStart(), index, stride);
    }
    D3D12_GPU_DESCRIPTOR_HANDLE gpu(UINT index) const {
        return CD3DX12_GPU_DESCRIPTOR_HANDLE(heap->GetGPUDescriptorHandleForHeapStart(), index, stride);
    }
};

constexpr UINT k_max_views = 65536;
constexpr UINT k_max_samplers = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
constexpr UINT k_max_bindings = 16;
using Entries = std::vector<BindGroupLayoutEntry>;
struct Group {
    BindGroupLayoutHandle layout;
    std::vector<BindGroupEntry> entries;
};

struct Shader {
    ShaderStage stage;
    std::vector<std::byte> bytecode;
};

struct Layout {
    ComPtr<ID3D12RootSignature> signature;
    std::uint32_t constants_size = 0;
    bool bindless = false;
    BindGroupLayoutHandle group{};
};

struct ComputePipeline {
    ComPtr<ID3D12PipelineState> state;
    Layout layout;
};

struct Pipeline {
    ComPtr<ID3D12PipelineState> state;
    Layout layout;
    D3D12_PRIMITIVE_TOPOLOGY topology;
    TextureFormat color_format;
    bool has_depth;
    UINT stride = 0;
};

struct Buffer {
    ComPtr<D3D12MA::Allocation> allocation;
    std::uint64_t size;
    BufferUsage usage;
    MemoryType memory;
};

struct Swapchain {
    ComPtr<IDXGISwapChain3> native;
    ComPtr<ID3D12DescriptorHeap> render_targets;
    std::array<TextureHandle, k_image_count> images{};
    SwapchainInfo info;
    SDL_Window *window = nullptr;
    UINT flags = 0;
    UINT sync_interval = 1;
    bool acquired = false;
};

struct Texture {
    ComPtr<D3D12MA::Allocation> allocation;
    ComPtr<ID3D12DescriptorHeap> attachment;
    ComPtr<ID3D12Resource> resource;
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor;
    SwapchainHandle chain;
    TextureDesc desc{};
    // Abandoned and rejected lists must not commit their transitions.
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    D3D12_RESOURCE_STATES pending = D3D12_RESOURCE_STATE_COMMON;
};

[[nodiscard]] DeviceError reportError(HRESULT result, std::string_view operation) noexcept {
    log::error(k_log_category, "{} failed (HRESULT {:#010x})", operation, static_cast<std::uint32_t>(result));
    return result == E_OUTOFMEMORY ? DeviceError::OutOfMemory : DeviceError::BackendFailure;
}

[[nodiscard]] DXGI_FORMAT toDxgiFormat(TextureFormat format) noexcept {
    switch (format) {
    case TextureFormat::R8Unorm:
        return DXGI_FORMAT_R8_UNORM;
    case TextureFormat::Rgba8Unorm:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case TextureFormat::Bgra8Unorm:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case TextureFormat::D24UnormS8Uint:
        return DXGI_FORMAT_D24_UNORM_S8_UINT;
    }
    return DXGI_FORMAT_UNKNOWN;
}

bool has(TextureUsage usage, TextureUsage bit) noexcept {
    return (static_cast<UINT>(usage) & static_cast<UINT>(bit)) != 0;
}

struct BufferSync {
    D3D12_BARRIER_SYNC sync;
    D3D12_BARRIER_ACCESS access;
    D3D12_RESOURCE_STATES legacy;
};

[[nodiscard]] BufferSync toBufferSync(BufferState state) noexcept {
    switch (state) {
    case BufferState::ShaderRead:
        return {D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE};
    case BufferState::ShaderWrite:
        return {D3D12_BARRIER_SYNC_ALL_SHADING, D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
    case BufferState::CopySource:
        return {D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
    case BufferState::CopyDestination:
        return {D3D12_BARRIER_SYNC_COPY, D3D12_BARRIER_ACCESS_COPY_DEST, D3D12_RESOURCE_STATE_COPY_DEST};
    case BufferState::IndirectArgument:
        return {D3D12_BARRIER_SYNC_EXECUTE_INDIRECT, D3D12_BARRIER_ACCESS_INDIRECT_ARGUMENT,
                D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT};
    case BufferState::Automatic:
    case BufferState::Common:
        return {D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS, D3D12_RESOURCE_STATE_COMMON};
    }
    return {D3D12_BARRIER_SYNC_NONE, D3D12_BARRIER_ACCESS_NO_ACCESS, D3D12_RESOURCE_STATE_COMMON};
}

class D3D12Device;

class D3D12CommandList final : public PresentationCommandList {
  public:
    explicit D3D12CommandList(D3D12Device &device) noexcept : m_device(device) {}

    void barrier(std::span<const BufferBarrier> buffers, std::span<const TextureBarrier> textures) noexcept override;
    void beginDebugMarker(std::string_view) noexcept override {}
    void endDebugMarker() noexcept override {}
    void beginRenderPass(const RenderPassBeginInfo &description) noexcept override;
    void endRenderPass() noexcept override;
    void setViewport(float x, float y, float width, float height) noexcept override;
    void setScissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) noexcept override;
    void bindGraphicsPipeline(GraphicsPipelineHandle pipeline,
                              std::span<const BindGroupHandle> groups) noexcept override;
    void pushConstants(const void *data, std::uint32_t size) noexcept override;
    void draw(std::uint32_t vertex_count, std::uint32_t instance_count, std::uint32_t first_vertex,
              std::uint32_t first_instance) noexcept override;
    std::expected<void, DeviceError> bindComputePipeline(ComputePipelineHandle handle) noexcept override;
    std::expected<void, DeviceError> dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept override;
    std::expected<void, DeviceError> drawIndirect(BufferHandle handle, std::uint64_t offset,
                                                  std::uint32_t count) noexcept override;
    void bindVertexBuffer(BufferHandle buffer, std::uint64_t offset) noexcept override;
    void bindIndexBuffer(BufferHandle buffer, std::uint64_t offset, bool index32) noexcept override;
    void drawIndexed(UINT count, UINT instances, UINT first, int base, UINT first_instance) noexcept override;
    void copyBufferToTexture(BufferHandle source, TextureHandle destination) noexcept override {
        copyTexture(source, destination, true);
    }
    void copyTextureToBuffer(TextureHandle source, BufferHandle destination) noexcept override {
        copyTexture(destination, source, false);
    }
    void copyBuffer(BufferHandle source, BufferHandle destination, std::uint64_t size) noexcept override;

  private:
    friend class D3D12Device;
    void copyTexture(BufferHandle buffer, TextureHandle texture, bool upload) noexcept;
    void transition(Texture &texture, D3D12_RESOURCE_STATES state) noexcept;
    Result<> bindGroup(const Layout &layout, BindGroupHandle group) noexcept;
    void transitionBackbuffer(bool begin_pass) noexcept;
    void bindLayout(const Layout &layout, bool compute) noexcept;

    D3D12Device &m_device;
    ComPtr<ID3D12CommandAllocator> m_allocator;
    ComPtr<ID3D12GraphicsCommandList> m_commands;
    ComPtr<ID3D12GraphicsCommandList7> m_enhanced_commands;
    ID3D12Resource *m_target = nullptr;
    std::vector<ComPtr<D3D12MA::Allocation>> m_staging;
    TextureHandle m_color;
    bool m_has_depth = false;
    D3D12_VERTEX_BUFFER_VIEW m_vertex{};
    UINT m_indices = 0;
    TextureFormat m_target_format = TextureFormat::Bgra8Unorm;
    bool m_bound_pipeline = false;
    bool m_bound_compute = false;
    std::uint32_t m_constants_size = 0;
};

class D3D12Device final : public PresentationDevice {
  public:
    using PresentationDevice::destroy;
    explicit D3D12Device(D3D12Runtime runtime, SDL_Window *window, bool validation);
    ~D3D12Device() override { static_cast<void>(waitIdle()); }
    [[nodiscard]] std::expected<void, DeviceError> initialize();

    [[nodiscard]] const Capabilities &getCapabilities() const noexcept override { return m_capabilities; }
    [[nodiscard]] std::string_view getDeviceName() const noexcept override { return m_name; }
    Result<TextureHandle> createTexture(const TextureDesc &desc) override;
    Result<TextureViewHandle> createTextureView(const TextureViewDesc &desc) override;
    Result<SamplerHandle> createSampler(const SamplerDesc &desc) override;
    Result<BindGroupLayoutHandle> createBindGroupLayout(const BindGroupLayoutDesc &desc) override;
    Result<BindGroupHandle> createBindGroup(const BindGroupDesc &desc) override;
    Result<> destroy(TextureHandle handle) noexcept override;
    Result<> destroy(TextureViewHandle handle) noexcept override { return erase(m_views, handle); }
    Result<> destroy(SamplerHandle handle) noexcept override { return erase(m_samplers, handle); }
    Result<> destroy(BindGroupLayoutHandle handle) noexcept override { return erase(m_entries, handle); }
    Result<> destroy(BindGroupHandle handle) noexcept override { return erase(m_groups, handle); }
    [[nodiscard]] std::expected<BufferHandle, DeviceError> createBuffer(const BufferDesc &desc) override;
    [[nodiscard]] std::expected<void, DeviceError> writeBuffer(BufferHandle handle, std::span<const std::byte> data,
                                                               std::uint64_t offset) override;
    [[nodiscard]] std::expected<void, DeviceError> readBuffer(BufferHandle handle, std::span<std::byte> data,
                                                              std::uint64_t offset) override;
    [[nodiscard]] std::expected<std::uint32_t, DeviceError>
    getBufferDescriptorIndex(BufferHandle handle, BufferDescriptorAccess access) const noexcept override;
    [[nodiscard]] std::expected<void, DeviceError> destroy(BufferHandle handle) noexcept override {
        return erase(m_buffers, handle);
    }
    [[nodiscard]] bool isAlive(BufferHandle handle) const noexcept override {
        const std::lock_guard lock(m_mutex);
        return m_buffers.contains(handle);
    }
    [[nodiscard]] std::expected<ShaderModuleHandle, DeviceError>
    createShaderModule(const ShaderModuleDesc &desc) override;
    [[nodiscard]] std::expected<PipelineLayoutHandle, DeviceError>
    createPipelineLayout(const PipelineLayoutDesc &desc) override;
    [[nodiscard]] std::expected<GraphicsPipelineHandle, DeviceError>
    createGraphicsPipeline(const GraphicsPipelineDesc &desc) override;
    [[nodiscard]] std::expected<ComputePipelineHandle, DeviceError>
    createComputePipeline(const ComputePipelineDesc &desc) override;
    [[nodiscard]] std::expected<void, DeviceError> destroy(ShaderModuleHandle shader) noexcept override {
        return erase(m_shaders, shader);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(PipelineLayoutHandle layout) noexcept override {
        return erase(m_layouts, layout);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(GraphicsPipelineHandle pipeline) noexcept override {
        return erase(m_pipelines, pipeline);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(ComputePipelineHandle pipeline) noexcept override {
        return erase(m_compute_pipelines, pipeline);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(SwapchainHandle handle) noexcept override;
    [[nodiscard]] bool isAlive(TextureHandle texture) const noexcept override {
        const std::lock_guard lock(m_mutex);
        return m_textures.contains(texture);
    }
    [[nodiscard]] std::expected<SwapchainHandle, DeviceError> createSwapchain(const SwapchainDesc &desc) override;
    [[nodiscard]] std::expected<SwapchainInfo, DeviceError> getSwapchainInfo(SwapchainHandle handle) const override;
    [[nodiscard]] std::expected<TextureHandle, DeviceError> acquireNextImage(SwapchainHandle handle) override;
    [[nodiscard]] std::expected<void, DeviceError> resizeSwapchain(SwapchainHandle handle, std::uint32_t width,
                                                                   std::uint32_t height) override;
    [[nodiscard]] std::expected<void, DeviceError> present(SwapchainHandle handle) override;
    [[nodiscard]] std::expected<CommandList *, DeviceError> beginCommandList(QueueType queue) override;
    [[nodiscard]] std::expected<SubmitToken, DeviceError> submit(QueueType queue, std::span<CommandList *const> lists,
                                                                 std::span<const SyncPoint> waits) override;
    void beginFrame() noexcept override {}
    void endFrame() noexcept override;
    [[nodiscard]] std::expected<void, DeviceError> waitIdle() noexcept override;

  private:
    friend class D3D12CommandList;

    template <typename T, typename Handle>
    std::expected<void, DeviceError> erase(ResourcePool<T, Handle> &pool, Handle handle) noexcept {
        const std::lock_guard lock(m_mutex);
        if (m_recording) {
            return std::unexpected(DeviceError::InvalidState);
        }
        if (!pool.erase(handle)) {
            return std::unexpected(DeviceError::InvalidHandle);
        }
        return {};
    }

    [[nodiscard]] std::expected<void, DeviceError> waitForQueue() noexcept;
    [[nodiscard]] std::expected<void, DeviceError> createBackbuffers(SwapchainHandle handle, Swapchain &chain) noexcept;
    void releaseBackbuffers(Swapchain &chain) noexcept;
    [[nodiscard]] DeviceError reportDeviceError(HRESULT result, std::string_view operation) const noexcept;
    void writeBufferDescriptors(BufferHandle handle, const Buffer &buffer) noexcept;

    D3D12Runtime m_runtime;
    SDL_Window *m_window;
    Capabilities m_capabilities;
    std::string m_name;
    mutable std::mutex m_mutex;
    ComPtr<ID3D12CommandQueue> m_queue;
    ComPtr<ID3D12Fence> m_fence;
    ComPtr<ID3D12DescriptorHeap> m_bindless_heap;
    ComPtr<ID3D12CommandSignature> m_draw_signature;
    D3D12_CPU_DESCRIPTOR_HANDLE m_descriptor_start{};
    UINT m_descriptor_stride = 0;
    std::uint64_t m_submitted = 0;
    bool m_recording = false;
    bool m_queue_failed = false;
    ResourcePool<Swapchain, SwapchainHandle> m_swapchains;
    ResourcePool<Texture, TextureHandle> m_textures;
    DescriptorHeap m_view_heap;
    DescriptorHeap m_sampler_heap;
    ResourcePool<TextureHandle, TextureViewHandle> m_views;
    ResourcePool<D3D12_SAMPLER_DESC, SamplerHandle> m_samplers;
    ResourcePool<Entries, BindGroupLayoutHandle> m_entries;
    ResourcePool<Group, BindGroupHandle> m_groups;
    ResourcePool<Shader, ShaderModuleHandle> m_shaders;
    ResourcePool<Buffer, BufferHandle> m_buffers;
    ResourcePool<Layout, PipelineLayoutHandle> m_layouts;
    ResourcePool<Pipeline, GraphicsPipelineHandle> m_pipelines;
    ResourcePool<ComputePipeline, ComputePipelineHandle> m_compute_pipelines;
    D3D12CommandList m_list{*this};
};

D3D12Device::D3D12Device(D3D12Runtime runtime, SDL_Window *window, bool validation)
    : m_runtime(std::move(runtime)), m_window(window),
      m_capabilities{
          .supportsValidation = validation, .supportsPresentation = window != nullptr, .supportsDxbc = true} {
    DXGI_ADAPTER_DESC1 description{};
    std::array<char, 512> name{};
    if (SUCCEEDED(m_runtime.adapter->GetDesc1(&description))) {
        WideCharToMultiByte(CP_UTF8, 0, description.Description, -1, name.data(), static_cast<int>(name.size()),
                            nullptr, nullptr);
    }
    m_name = name[0] == '\0' ? "D3D12" : name.data();
}

std::expected<void, DeviceError> D3D12Device::initialize() {
    D3D12_COMMAND_QUEUE_DESC desc{};
    desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    auto result = m_runtime.device->CreateCommandQueue(&desc, IID_ID3D12CommandQueue,
                                                       reinterpret_cast<void **>(m_queue.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "CreateCommandQueue"));
    }
    result = m_runtime.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence,
                                           reinterpret_cast<void **>(m_fence.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "CreateFence"));
    }
    static_assert(sizeof(DrawIndirectArguments) == sizeof(D3D12_DRAW_ARGUMENTS));
    D3D12_INDIRECT_ARGUMENT_DESC argument{};
    argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
    const D3D12_COMMAND_SIGNATURE_DESC signature{sizeof(DrawIndirectArguments), 1, &argument, 0};
    result = m_runtime.device->CreateCommandSignature(&signature, nullptr, IID_ID3D12CommandSignature,
                                                      reinterpret_cast<void **>(m_draw_signature.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Create draw command signature"));
    }
    m_capabilities.supportsIndirectDraw = true;
    result = m_view_heap.create(m_runtime.device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, k_max_views);
    if (SUCCEEDED(result)) {
        result = m_sampler_heap.create(m_runtime.device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, k_max_samplers);
    }
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Create D3D12 texture descriptor heaps"));
    }

    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    if (SUCCEEDED(m_runtime.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) &&
        options.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_3) {
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap.NumDescriptors = k_bindless_descriptors;
        heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        result = m_runtime.device->CreateDescriptorHeap(&heap, IID_ID3D12DescriptorHeap,
                                                        reinterpret_cast<void **>(m_bindless_heap.GetAddressOf()));
        if (FAILED(result)) {
            return std::unexpected(reportError(result, "Create bindless resource heap"));
        }
#if defined(_MSC_VER)
        m_descriptor_start = m_bindless_heap->GetCPUDescriptorHandleForHeapStart();
#else
        m_bindless_heap->GetCPUDescriptorHandleForHeapStart(&m_descriptor_start);
#endif
        m_descriptor_stride = m_runtime.device->GetDescriptorHandleIncrementSize(heap.Type);
        m_capabilities.supportsBindlessBuffers = true;
    }
    return {};
}

std::expected<BufferHandle, DeviceError> D3D12Device::createBuffer(const BufferDesc &desc) {
    const bool storage = (desc.usage & BufferUsage::Storage) != BufferUsage::None;
    if (desc.size == 0 || desc.usage == BufferUsage::None ||
        (storage && (desc.size % sizeof(std::uint32_t) != 0 || desc.size / sizeof(std::uint32_t) > UINT_MAX))) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    if (storage && desc.memory != MemoryType::GpuOnly) {
        return std::unexpected(DeviceError::Unsupported);
    }
    D3D12MA::ALLOCATION_DESC allocation{};
    D3D12_RESOURCE_STATES initial_state = D3D12_RESOURCE_STATE_COMMON;
    switch (desc.memory) {
    case MemoryType::GpuOnly:
        allocation.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        break;
    case MemoryType::Upload:
        allocation.HeapType = D3D12_HEAP_TYPE_UPLOAD;
        initial_state = D3D12_RESOURCE_STATE_GENERIC_READ;
        break;
    case MemoryType::Readback:
        allocation.HeapType = D3D12_HEAP_TYPE_READBACK;
        initial_state = D3D12_RESOURCE_STATE_COPY_DEST;
        break;
    }
    const auto flags = storage ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
    const auto native = CD3DX12_RESOURCE_DESC::Buffer(desc.size, flags);
    Buffer buffer{{}, desc.size, desc.usage, desc.memory};
    const auto result = m_runtime.allocator->CreateResource(
        &allocation, &native, initial_state, nullptr, buffer.allocation.GetAddressOf(), IID_ID3D12Resource, nullptr);
    if (FAILED(result)) {
        return std::unexpected(reportDeviceError(result, "Allocate D3D12 buffer"));
    }
    const std::lock_guard lock(m_mutex);
    const auto handle = m_buffers.emplace(std::move(buffer));
    if (handle && storage && m_bindless_heap && handle->getIndex() < k_bindless_descriptors / 2) {
        writeBufferDescriptors(*handle, *m_buffers.get(*handle));
    }
    return handle;
}

void D3D12Device::writeBufferDescriptors(BufferHandle handle, const Buffer &buffer) noexcept {
    const auto count = static_cast<UINT>(buffer.size / sizeof(std::uint32_t));
    auto descriptor = m_descriptor_start;
    descriptor.ptr += static_cast<SIZE_T>(handle.getIndex()) * 2 * m_descriptor_stride;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R32_TYPELESS;
    srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Buffer.NumElements = count;
    srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
    m_runtime.device->CreateShaderResourceView(buffer.allocation->GetResource(), &srv, descriptor);
    descriptor.ptr += m_descriptor_stride;
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
    uav.Format = DXGI_FORMAT_R32_TYPELESS;
    uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    uav.Buffer.NumElements = count;
    uav.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
    m_runtime.device->CreateUnorderedAccessView(buffer.allocation->GetResource(), nullptr, &uav, descriptor);
}

std::expected<std::uint32_t, DeviceError>
D3D12Device::getBufferDescriptorIndex(BufferHandle handle, BufferDescriptorAccess access) const noexcept {
    const std::lock_guard lock(m_mutex);
    const auto *buffer = m_buffers.get(handle);
    if (!buffer) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (!m_bindless_heap || (buffer->usage & BufferUsage::Storage) == BufferUsage::None) {
        return std::unexpected(DeviceError::Unsupported);
    }
    if (handle.getIndex() >= k_bindless_descriptors / 2) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    return handle.getIndex() * 2 + (access == BufferDescriptorAccess::ReadWrite ? 1U : 0U);
}

std::expected<void, DeviceError> D3D12Device::writeBuffer(BufferHandle handle, std::span<const std::byte> data,
                                                          std::uint64_t offset) {
    const std::lock_guard lock(m_mutex);
    const auto *buffer = m_buffers.get(handle);
    if (!buffer) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (buffer->memory != MemoryType::Upload) {
        return std::unexpected(DeviceError::Unsupported);
    }
    if (offset > buffer->size || data.size() > buffer->size - offset) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    if (data.empty()) {
        return {};
    }
    auto *resource = buffer->allocation->GetResource();
    void *mapped = nullptr;
    constexpr D3D12_RANGE no_bytes{0, 0};
    const auto result = resource->Map(0, &no_bytes, &mapped);
    if (FAILED(result)) {
        return std::unexpected(reportDeviceError(result, "Map D3D12 upload buffer"));
    }
    std::memcpy(static_cast<std::byte *>(mapped) + offset, data.data(), data.size());
    const D3D12_RANGE written{offset, offset + data.size()};
    resource->Unmap(0, &written);
    return {};
}

std::expected<void, DeviceError> D3D12Device::readBuffer(BufferHandle handle, std::span<std::byte> data,
                                                         std::uint64_t offset) {
    const std::lock_guard lock(m_mutex);
    const auto *buffer = m_buffers.get(handle);
    if (!buffer) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (buffer->memory != MemoryType::Readback) {
        return std::unexpected(DeviceError::Unsupported);
    }
    if (offset > buffer->size || data.size() > buffer->size - offset) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    if (data.empty()) {
        return {};
    }
    auto *resource = buffer->allocation->GetResource();
    void *mapped = nullptr;
    const D3D12_RANGE requested{offset, offset + data.size()};
    const auto result = resource->Map(0, &requested, &mapped);
    if (FAILED(result)) {
        return std::unexpected(reportDeviceError(result, "Map D3D12 readback buffer"));
    }
    std::memcpy(data.data(), static_cast<const std::byte *>(mapped) + offset, data.size());
    constexpr D3D12_RANGE no_bytes{0, 0};
    resource->Unmap(0, &no_bytes);
    return {};
}

Result<TextureHandle> D3D12Device::createTexture(const TextureDesc &desc) {
    const bool depth = has(desc.usage, TextureUsage::DepthStencil);
    const bool color = has(desc.usage, TextureUsage::RenderTarget);
    if (!desc.width || !desc.height || desc.width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        desc.height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || desc.usage == TextureUsage::None ||
        depth != (desc.format == TextureFormat::D24UnormS8Uint) || (depth && color) ||
        toDxgiFormat(desc.format) == DXGI_FORMAT_UNKNOWN) {
        return invalid;
    }
    if (desc.depth != 1 || desc.mipLevels != 1 || desc.arrayLayers != 1 || desc.memory != MemoryType::GpuOnly ||
        has(desc.usage, TextureUsage::Storage) || (depth && desc.usage != TextureUsage::DepthStencil)) {
        return unsupported;
    }
    Texture texture{};
    texture.desc = desc;
    texture.desc.debugName = {};
    const auto flags = depth   ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL
                       : color ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET
                               : D3D12_RESOURCE_FLAG_NONE;
    const auto native =
        CD3DX12_RESOURCE_DESC::Tex2D(toDxgiFormat(desc.format), desc.width, desc.height, 1, 1, 1, 0, flags);
    D3D12MA::ALLOCATION_DESC allocation{};
    allocation.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    auto result =
        m_runtime.allocator->CreateResource(&allocation, &native, texture.state, nullptr,
                                            texture.allocation.GetAddressOf(), IID_PPV_ARGS(&texture.resource));
    if (FAILED(result)) {
        return std::unexpected(reportDeviceError(result, "Allocate D3D12 texture"));
    }
    if (depth || color) {
        const D3D12_DESCRIPTOR_HEAP_DESC heap{depth ? D3D12_DESCRIPTOR_HEAP_TYPE_DSV : D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
                                              1};
        result = m_runtime.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&texture.attachment));
        if (FAILED(result)) {
            return std::unexpected(reportDeviceError(result, "Create D3D12 attachment heap"));
        }
        texture.descriptor = texture.attachment->GetCPUDescriptorHandleForHeapStart();
        if (depth) {
            m_runtime.device->CreateDepthStencilView(texture.resource.Get(), nullptr, texture.descriptor);
        } else {
            m_runtime.device->CreateRenderTargetView(texture.resource.Get(), nullptr, texture.descriptor);
        }
    }
    const std::lock_guard lock(m_mutex);
    return m_textures.emplace(std::move(texture));
}

Result<> D3D12Device::destroy(TextureHandle handle) noexcept {
    const std::lock_guard lock(m_mutex);
    const auto *texture = m_textures.get(handle);
    if (!texture)
        return stale;
    if (m_recording || texture->chain.isValid())
        return std::unexpected(DeviceError::InvalidState);
    m_textures.erase(handle);
    return {};
}

Result<TextureViewHandle> D3D12Device::createTextureView(const TextureViewDesc &desc) {
    const std::lock_guard lock(m_mutex);
    const auto *texture = m_textures.get(desc.texture);
    if (!texture)
        return stale;
    if (!has(texture->desc.usage, TextureUsage::Sampled))
        return invalid;
    auto handle = m_views.emplace(desc.texture);
    if (!handle)
        return handle;
    if (handle->getIndex() >= k_max_views) {
        m_views.erase(*handle);
        return std::unexpected(DeviceError::OutOfMemory);
    }
    m_runtime.device->CreateShaderResourceView(texture->resource.Get(), nullptr, m_view_heap.cpu(handle->getIndex()));
    return handle;
}

Result<SamplerHandle> D3D12Device::createSampler(const SamplerDesc &desc) {
    const auto address = [](AddressMode mode) {
        return mode == AddressMode::Repeat           ? D3D12_TEXTURE_ADDRESS_MODE_WRAP
               : mode == AddressMode::MirroredRepeat ? D3D12_TEXTURE_ADDRESS_MODE_MIRROR
                                                     : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    };
    const auto filter = [](FilterMode mode) {
        return mode == FilterMode::Linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    };
    D3D12_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_ENCODE_BASIC_FILTER(filter(desc.min_filter), filter(desc.mag_filter),
                                               D3D12_FILTER_TYPE_POINT, D3D12_FILTER_REDUCTION_TYPE_STANDARD);
    sampler.AddressU = address(desc.address_u);
    sampler.AddressV = address(desc.address_v);
    sampler.AddressW = address(desc.address_w);
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1;
    const std::lock_guard lock(m_mutex);
    auto handle = m_samplers.emplace(sampler);
    if (!handle)
        return handle;
    if (handle->getIndex() >= k_max_samplers) {
        m_samplers.erase(*handle);
        return std::unexpected(DeviceError::OutOfMemory);
    }
    m_runtime.device->CreateSampler(&sampler, m_sampler_heap.cpu(handle->getIndex()));
    return handle;
}

Result<BindGroupLayoutHandle> D3D12Device::createBindGroupLayout(const BindGroupLayoutDesc &desc) try {
    if (desc.entries.size() > k_max_bindings)
        return unsupported;
    for (const auto &entry : desc.entries) {
        if (entry.visibility == ShaderStage::Compute || entry.type == BindingType::StorageBuffer)
            return unsupported;
        if (std::ranges::count(desc.entries, entry.binding, &BindGroupLayoutEntry::binding) != 1)
            return invalid;
    }
    const std::lock_guard lock(m_mutex);
    return m_entries.emplace(Entries(desc.entries.begin(), desc.entries.end()));
} catch (const std::bad_alloc &) {
    return std::unexpected(DeviceError::OutOfMemory);
}

Result<BindGroupHandle> D3D12Device::createBindGroup(const BindGroupDesc &desc) try {
    const std::lock_guard lock(m_mutex);
    const auto *entries = m_entries.get(desc.layout);
    if (!entries)
        return stale;
    if (desc.entries.size() != entries->size())
        return invalid;
    Group group{desc.layout, {}};
    for (const auto &slot : *entries) {
        const auto it = std::ranges::find(desc.entries, slot.binding, &BindGroupEntry::binding);
        if (it == desc.entries.end())
            return invalid;
        if (slot.type == BindingType::UniformBuffer) {
            const auto *buffer = m_buffers.get(it->buffer);
            if (!buffer)
                return stale;
            if ((buffer->usage & BufferUsage::Constant) == BufferUsage::None || buffer->memory != MemoryType::Upload ||
                it->offset % D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT || it->offset >= buffer->size ||
                it->size > buffer->size - it->offset)
                return invalid;
        } else {
            const auto *view = m_views.get(it->texture_view);
            if (!view || !m_textures.contains(*view) || !m_samplers.contains(it->sampler))
                return stale;
        }
        group.entries.push_back(*it);
    }
    return m_groups.emplace(std::move(group));
} catch (const std::bad_alloc &) {
    return std::unexpected(DeviceError::OutOfMemory);
}

std::expected<ShaderModuleHandle, DeviceError> D3D12Device::createShaderModule(const ShaderModuleDesc &desc) {
    constexpr char signature[] = "DXBC";
    const auto bytes = desc.dxil.empty() ? desc.dxbc : desc.dxil;
    if (bytes.size() < 32 || std::memcmp(bytes.data(), signature, sizeof(signature) - 1) != 0) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    try {
        const std::lock_guard lock(m_mutex);
        return m_shaders.emplace(Shader{desc.stage, {bytes.begin(), bytes.end()}});
    } catch (const std::bad_alloc &) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
}

std::expected<PipelineLayoutHandle, DeviceError> D3D12Device::createPipelineLayout(const PipelineLayoutDesc &desc) {
    if (desc.bind_groups.size() > 1 || (desc.bindless_buffers && (!m_bindless_heap || !desc.bind_groups.empty()))) {
        return std::unexpected(DeviceError::Unsupported);
    }
    if (desc.push_constant_size > 128 || desc.push_constant_size % sizeof(UINT) != 0) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    const std::lock_guard lock(m_mutex);
    Layout layout{{}, desc.push_constant_size, desc.bindless_buffers};
    std::array<CD3DX12_ROOT_PARAMETER1, 1 + 2 * k_max_bindings> parameters{};
    std::array<CD3DX12_DESCRIPTOR_RANGE1, 2 * k_max_bindings> ranges{};
    UINT range_count = 0;
    UINT count = 0;
    if (desc.push_constant_size) {
        parameters[count++].InitAsConstants(desc.push_constant_size / 4, 0);
    }
    if (!desc.bind_groups.empty()) {
        layout.group = desc.bind_groups.front();
        const auto *entries = m_entries.get(layout.group);
        if (!entries)
            return stale;
        // FXC assigns consecutive registers per stage and resource class. Push constants occupy b0.
        UINT images[2]{};
        UINT uniforms[2]{count, count};
        for (const auto &entry : *entries) {
            const bool vertex = entry.visibility == ShaderStage::Vertex;
            const auto visibility = vertex ? D3D12_SHADER_VISIBILITY_VERTEX : D3D12_SHADER_VISIBILITY_PIXEL;
            if (entry.type == BindingType::UniformBuffer) {
                parameters[count++].InitAsConstantBufferView(uniforms[vertex]++, 0, D3D12_ROOT_DESCRIPTOR_FLAG_NONE,
                                                             visibility);
            } else {
                const auto reg = images[vertex]++;
                for (auto type : {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER}) {
                    auto &range = ranges[range_count++];
                    range.Init(type, 1, reg);
                    parameters[count++].InitAsDescriptorTable(1, &range, visibility);
                }
            }
        }
    }
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC signature{};
    signature.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    signature.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    signature.Desc_1_1.NumParameters = count;
    signature.Desc_1_1.pParameters = parameters.data();
    if (desc.bindless_buffers) {
        signature.Desc_1_1.Flags |= D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED;
    }
    ComPtr<ID3DBlob> bytecode;
    ComPtr<ID3DBlob> errors;
    auto result = D3D12SerializeVersionedRootSignature(&signature, bytecode.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Serialize root signature"));
    }
    result = m_runtime.device->CreateRootSignature(0, bytecode->GetBufferPointer(), bytecode->GetBufferSize(),
                                                   IID_ID3D12RootSignature,
                                                   reinterpret_cast<void **>(layout.signature.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Create root signature"));
    }
    return m_layouts.emplace(std::move(layout));
}

std::expected<GraphicsPipelineHandle, DeviceError>
D3D12Device::createGraphicsPipeline(const GraphicsPipelineDesc &desc) {
    if (desc.color_formats.size() != 1 || desc.vertex_buffers.size() > 1 ||
        (desc.has_depth && desc.depth_format != TextureFormat::D24UnormS8Uint) ||
        (!desc.has_depth && (desc.depth_test || desc.depth_write))) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const auto color = desc.color_formats.front();
    if (color != TextureFormat::R8Unorm && color != TextureFormat::Rgba8Unorm && color != TextureFormat::Bgra8Unorm) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const std::lock_guard lock(m_mutex);
    const auto *layout = m_layouts.get(desc.layout);
    const auto *vertex = m_shaders.get(desc.vertex_shader);
    const auto *pixel = m_shaders.get(desc.fragment_shader);
    if (!layout || !vertex || !pixel) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (vertex->stage != ShaderStage::Vertex || pixel->stage != ShaderStage::Fragment) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC native{};
    native.pRootSignature = layout->signature.Get();
    native.VS = {vertex->bytecode.data(), vertex->bytecode.size()};
    native.PS = {pixel->bytecode.data(), pixel->bytecode.size()};
    native.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    if (desc.blend == BlendMode::Alpha) {
        auto &target = native.BlendState.RenderTarget[0];
        target.BlendEnable = TRUE;
        target.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        target.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        target.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    }
    native.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    native.DepthStencilState.DepthEnable = desc.depth_test;
    native.DepthStencilState.DepthWriteMask =
        desc.depth_write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    native.DepthStencilState.DepthFunc = static_cast<D3D12_COMPARISON_FUNC>(UINT(desc.depth_compare) + 1);
    if (desc.has_depth)
        native.DSVFormat = toDxgiFormat(desc.depth_format);
    native.SampleMask = UINT_MAX;
    native.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    switch (desc.cull) {
    case CullMode::None:
        native.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        break;
    case CullMode::Front:
        native.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
        break;
    case CullMode::Back:
        native.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        break;
    }
    native.PrimitiveTopologyType = desc.topology == PrimitiveTopology::LineList
                                       ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE
                                       : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    native.NumRenderTargets = 1;
    native.RTVFormats[0] = toDxgiFormat(color);
    native.SampleDesc.Count = 1;
    Pipeline pipeline{{}, *layout, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, color, desc.has_depth};
    ComPtr<ID3D11ShaderReflection> reflection;
    std::array<D3D12_INPUT_ELEMENT_DESC, D3D12_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT> inputs{};
    if (!desc.vertex_buffers.empty()) {
        const auto &vb = desc.vertex_buffers.front();
        if (!vb.stride || vb.stride > D3D12_REQ_MULTI_ELEMENT_STRUCTURE_SIZE_IN_BYTES ||
            vb.attributes.size() > inputs.size() ||
            FAILED(D3DReflect(native.VS.pShaderBytecode, native.VS.BytecodeLength, IID_PPV_ARGS(&reflection))))
            return invalid;
        constexpr DXGI_FORMAT formats[]{DXGI_FORMAT_R32_FLOAT,       DXGI_FORMAT_R32G32_FLOAT,
                                        DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                        DXGI_FORMAT_R8G8B8A8_UNORM,  DXGI_FORMAT_R8G8B8A8_UINT};
        constexpr UINT sizes[]{4, 8, 12, 16, 4, 4};
        for (const auto &a : vb.attributes) {
            D3D11_SIGNATURE_PARAMETER_DESC sig{};
            if (UINT(a.format) >= std::size(formats) || a.offset >= vb.stride ||
                sizes[UINT(a.format)] > vb.stride - a.offset ||
                FAILED(reflection->GetInputParameterDesc(a.location, &sig)))
                return invalid;
            inputs[native.InputLayout.NumElements++] = {sig.SemanticName,
                                                        sig.SemanticIndex,
                                                        formats[UINT(a.format)],
                                                        0,
                                                        a.offset,
                                                        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                                                        0};
        }
        native.InputLayout.pInputElementDescs = inputs.data();
        pipeline.stride = vb.stride;
    }
    switch (desc.topology) {
    case PrimitiveTopology::TriangleList:
        break;
    case PrimitiveTopology::TriangleStrip:
        pipeline.topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
        break;
    case PrimitiveTopology::LineList:
        pipeline.topology = D3D_PRIMITIVE_TOPOLOGY_LINELIST;
        break;
    }
    const auto result = m_runtime.device->CreateGraphicsPipelineState(
        &native, IID_ID3D12PipelineState, reinterpret_cast<void **>(pipeline.state.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Create D3D12 graphics pipeline"));
    }
    return m_pipelines.emplace(std::move(pipeline));
}

std::expected<ComputePipelineHandle, DeviceError> D3D12Device::createComputePipeline(const ComputePipelineDesc &desc) {
    const std::lock_guard lock(m_mutex);
    const auto *layout = m_layouts.get(desc.layout);
    const auto *shader = m_shaders.get(desc.shader);
    if (!layout || !shader) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (layout->group.isValid())
        return unsupported;
    if (shader->stage != ShaderStage::Compute) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    ComputePipeline pipeline{{}, *layout};
    D3D12_COMPUTE_PIPELINE_STATE_DESC native{};
    native.pRootSignature = layout->signature.Get();
    native.CS = {shader->bytecode.data(), shader->bytecode.size()};
    const auto result = m_runtime.device->CreateComputePipelineState(
        &native, IID_ID3D12PipelineState, reinterpret_cast<void **>(pipeline.state.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Create D3D12 compute pipeline"));
    }
    return m_compute_pipelines.emplace(std::move(pipeline));
}

std::expected<void, DeviceError> D3D12Device::createBackbuffers(SwapchainHandle handle, Swapchain &chain) noexcept {
    const auto stride = m_runtime.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor{};
#if defined(_MSC_VER)
    descriptor = chain.render_targets->GetCPUDescriptorHandleForHeapStart();
#else
    chain.render_targets->GetCPUDescriptorHandleForHeapStart(&descriptor);
#endif
    for (UINT index = 0; index < k_image_count; ++index) {
        Texture image{};
        image.descriptor = descriptor;
        image.chain = handle;
        image.desc = {.width = chain.info.width,
                      .height = chain.info.height,
                      .format = chain.info.format,
                      .usage = TextureUsage::RenderTarget};
        const auto result = chain.native->GetBuffer(index, IID_ID3D12Resource,
                                                    reinterpret_cast<void **>(image.resource.GetAddressOf()));
        if (FAILED(result)) {
            releaseBackbuffers(chain);
            return std::unexpected(reportDeviceError(result, "Get swapchain resource"));
        }
        m_runtime.device->CreateRenderTargetView(image.resource.Get(), nullptr, descriptor);
        const auto texture = m_textures.emplace(std::move(image));
        if (!texture) {
            releaseBackbuffers(chain);
            return std::unexpected(texture.error());
        }
        chain.images[index] = *texture;
        descriptor.ptr += stride;
    }
    return {};
}

void D3D12Device::releaseBackbuffers(Swapchain &chain) noexcept {
    for (auto &image : chain.images) {
        static_cast<void>(m_textures.erase(image));
        image = {};
    }
}

std::expected<SwapchainHandle, DeviceError> D3D12Device::createSwapchain(const SwapchainDesc &desc) {
    if (desc.width == 0 || desc.height == 0) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    auto *window = desc.native_window ? static_cast<SDL_Window *>(desc.native_window) : m_window;
    if (!window) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const auto hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }

    const std::lock_guard lock(m_mutex);
    Swapchain chain;
    chain.window = window;
    chain.sync_interval = desc.vsync ? 1 : 0;
    chain.info = {desc.width, desc.height, TextureFormat::Bgra8Unorm, k_image_count};
    BOOL tearing = FALSE;
    if (!desc.vsync &&
        SUCCEEDED(m_runtime.dxgi_factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing,
                                                              sizeof(tearing))) &&
        tearing) {
        chain.flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }
    DXGI_SWAP_CHAIN_DESC1 native{};
    native.Width = desc.width;
    native.Height = desc.height;
    native.Format = toDxgiFormat(chain.info.format);
    native.SampleDesc.Count = 1;
    native.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    native.BufferCount = k_image_count;
    native.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    native.Flags = chain.flags;
    ComPtr<IDXGISwapChain1> swapchain;
    auto result = m_runtime.dxgi_factory->CreateSwapChainForHwnd(m_queue.Get(), hwnd, &native, nullptr, nullptr,
                                                                 swapchain.GetAddressOf());
    if (FAILED(result)) {
        return std::unexpected(reportDeviceError(result, "CreateSwapChainForHwnd"));
    }
    result = swapchain.As(&chain.native);
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Query IDXGISwapChain3"));
    }
    result = m_runtime.dxgi_factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Disable DXGI Alt+Enter"));
    }
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap.NumDescriptors = k_image_count;
    result = m_runtime.device->CreateDescriptorHeap(&heap, IID_ID3D12DescriptorHeap,
                                                    reinterpret_cast<void **>(chain.render_targets.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(reportDeviceError(result, "Create RTV descriptor heap"));
    }
    const auto handle = m_swapchains.emplace(std::move(chain));
    if (!handle) {
        return handle;
    }
    const auto images = createBackbuffers(*handle, *m_swapchains.get(*handle));
    if (!images) {
        static_cast<void>(m_swapchains.erase(*handle));
        return std::unexpected(images.error());
    }
    return handle;
}

std::expected<SwapchainInfo, DeviceError> D3D12Device::getSwapchainInfo(SwapchainHandle handle) const {
    const std::lock_guard lock(m_mutex);
    const auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    return chain->info;
}

std::expected<TextureHandle, DeviceError> D3D12Device::acquireNextImage(SwapchainHandle handle) {
    const std::lock_guard lock(m_mutex);
    auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (m_recording || chain->acquired) {
        return std::unexpected(DeviceError::InvalidState);
    }
    int width = 0;
    int height = 0;
    const auto image = chain->images[chain->native->GetCurrentBackBufferIndex()];
    if (!SDL_GetWindowSizeInPixels(chain->window, &width, &height) || width <= 0 || height <= 0 ||
        static_cast<std::uint32_t>(width) != chain->info.width ||
        static_cast<std::uint32_t>(height) != chain->info.height || !image.isValid()) {
        return std::unexpected(DeviceError::Outdated);
    }
    chain->acquired = true;
    return image;
}

std::expected<void, DeviceError> D3D12Device::resizeSwapchain(SwapchainHandle handle, std::uint32_t width,
                                                              std::uint32_t height) {
    if (width == 0 || height == 0) {
        return std::unexpected(DeviceError::Outdated);
    }
    const std::lock_guard lock(m_mutex);
    auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (m_recording || chain->acquired) {
        return std::unexpected(DeviceError::InvalidState);
    }
    if (auto waited = waitForQueue(); !waited) {
        return waited;
    }
    releaseBackbuffers(*chain);
    const auto result = chain->native->ResizeBuffers(k_image_count, width, height, DXGI_FORMAT_UNKNOWN, chain->flags);
    if (FAILED(result)) {
        static_cast<void>(createBackbuffers(handle, *chain));
        return std::unexpected(reportDeviceError(result, "ResizeBuffers"));
    }
    chain->info.width = width;
    chain->info.height = height;
    return createBackbuffers(handle, *chain);
}

std::expected<void, DeviceError> D3D12Device::destroy(SwapchainHandle handle) noexcept {
    const std::lock_guard lock(m_mutex);
    auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (m_recording) {
        return std::unexpected(DeviceError::InvalidState);
    }
    if (auto waited = waitForQueue(); !waited) {
        return waited;
    }
    releaseBackbuffers(*chain);
    static_cast<void>(m_swapchains.erase(handle));
    return {};
}

std::expected<void, DeviceError> D3D12Device::present(SwapchainHandle handle) {
    const std::lock_guard lock(m_mutex);
    auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (m_recording || !chain->acquired || m_queue_failed) {
        return std::unexpected(DeviceError::InvalidState);
    }
    chain->acquired = false;
    const auto flags = chain->flags != 0 ? DXGI_PRESENT_ALLOW_TEARING : 0;
    const auto result = chain->native->Present(chain->sync_interval, flags);
    if (result == DXGI_STATUS_OCCLUDED) {
        return std::unexpected(DeviceError::Outdated);
    }
    if (FAILED(result)) {
        return std::unexpected(reportDeviceError(result, "Present"));
    }
    return {};
}

DeviceError D3D12Device::reportDeviceError(HRESULT result, std::string_view operation) const noexcept {
    if (FAILED(m_runtime.device->GetDeviceRemovedReason())) {
        ComPtr<ID3D12DeviceRemovedExtendedData> dred;
        if (SUCCEEDED(m_runtime.device->QueryInterface(IID_ID3D12DeviceRemovedExtendedData,
                                                       reinterpret_cast<void **>(dred.GetAddressOf())))) {
            D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT breadcrumbs{};
            if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput(&breadcrumbs))) {
                for (auto *node = breadcrumbs.pHeadAutoBreadcrumbNode; node; node = node->pNext) {
                    const auto completed = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
                    log::error(k_log_category, "DRED command list {} completed {}/{} operations",
                               node->pCommandListDebugNameA ? node->pCommandListDebugNameA : "<unnamed>", completed,
                               node->BreadcrumbCount);
                }
            }
            D3D12_DRED_PAGE_FAULT_OUTPUT page_fault{};
            if (SUCCEEDED(dred->GetPageFaultAllocationOutput(&page_fault))) {
                log::error(k_log_category, "DRED page fault address {:#x}", page_fault.PageFaultVA);
            }
        }
    }
    return reportError(result, operation);
}

std::expected<void, DeviceError> D3D12Device::waitForQueue() noexcept {
    if (!m_queue || !m_fence) {
        return {};
    }
    const auto value = ++m_submitted;
    auto result = m_queue->Signal(m_fence.Get(), value);
    if (SUCCEEDED(result)) {
        result = m_fence->SetEventOnCompletion(value, nullptr);
    }
    if (SUCCEEDED(result)) {
        result = m_runtime.device->GetDeviceRemovedReason();
    }
    if (FAILED(result)) {
        m_queue_failed = true;
        return std::unexpected(reportDeviceError(result, "Wait for D3D12 queue"));
    }
    return {};
}

std::expected<void, DeviceError> D3D12Device::waitIdle() noexcept {
    const std::lock_guard lock(m_mutex);
    return waitForQueue();
}

std::expected<CommandList *, DeviceError> D3D12Device::beginCommandList(QueueType queue) {
    if (queue != QueueType::Graphics) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const std::lock_guard lock(m_mutex);
    if (m_recording || m_queue_failed) {
        return std::unexpected(DeviceError::InvalidState);
    }
    HRESULT result;
    if (m_list.m_commands) {
        result = m_list.m_allocator->Reset();
        if (SUCCEEDED(result)) {
            result = m_list.m_commands->Reset(m_list.m_allocator.Get(), nullptr);
        }
    } else {
        result = m_runtime.device->CreateCommandAllocator(
            D3D12_COMMAND_LIST_TYPE_DIRECT, IID_ID3D12CommandAllocator,
            reinterpret_cast<void **>(m_list.m_allocator.ReleaseAndGetAddressOf()));
        if (SUCCEEDED(result)) {
            result = m_runtime.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_list.m_allocator.Get(),
                                                         nullptr, IID_ID3D12GraphicsCommandList,
                                                         reinterpret_cast<void **>(m_list.m_commands.GetAddressOf()));
        }
        if (SUCCEEDED(result) && m_runtime.enhanced_barriers) {
            result = m_list.m_commands->QueryInterface(
                IID_ID3D12GraphicsCommandList7, reinterpret_cast<void **>(m_list.m_enhanced_commands.GetAddressOf()));
            if (FAILED(result)) {
                m_list.m_commands.Reset();
            }
        }
    }
    if (FAILED(result)) {
        return std::unexpected(reportDeviceError(result, "Begin D3D12 graphics command list"));
    }
    m_textures.visit([](Texture &texture) { texture.pending = texture.state; });
    m_list.m_staging.clear();
    m_list.resetError();
    m_list.m_target = nullptr;
    m_list.m_bound_pipeline = false;
    m_list.m_bound_compute = false;
    m_list.m_constants_size = 0;
    m_recording = true;
    return &m_list;
}

std::expected<SubmitToken, DeviceError> D3D12Device::submit(QueueType queue, std::span<CommandList *const> lists,
                                                            std::span<const SyncPoint> waits) {
    const std::lock_guard lock(m_mutex);
    if (queue != QueueType::Graphics || lists.size() != 1) {
        return std::unexpected(DeviceError::Unsupported);
    }
    if (!m_recording || lists.front() != &m_list || m_queue_failed) {
        return std::unexpected(DeviceError::InvalidState);
    }
    if (std::ranges::any_of(waits, [this](const auto &point) { return point.token.value > m_submitted; })) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    m_recording = false;
    const auto result = m_list.m_commands->Close();
    if (FAILED(result)) {
        m_list.m_target = nullptr;
        m_list.m_enhanced_commands.Reset();
        m_list.m_commands.Reset();
        return std::unexpected(reportDeviceError(result, "Close command list"));
    }
    if (const auto error = m_list.getError()) {
        m_list.m_target = nullptr;
        return std::unexpected(*error);
    }
    if (m_list.m_target) {
        m_list.m_target = nullptr;
        return std::unexpected(DeviceError::InvalidState);
    }
    ID3D12CommandList *native[]{m_list.m_commands.Get()};
    m_queue->ExecuteCommandLists(1, native);
    if (auto waited = waitForQueue(); !waited) {
        return std::unexpected(waited.error());
    }
    m_textures.visit([](Texture &texture) { texture.state = texture.pending; });
    m_list.m_staging.clear();
    return SubmitToken{m_submitted};
}

void D3D12Device::endFrame() noexcept {
    const std::lock_guard lock(m_mutex);
    if (m_recording) {
        m_list.m_target = nullptr;
        static_cast<void>(m_list.m_commands->Close());
        m_list.m_enhanced_commands.Reset();
        m_list.m_commands.Reset();
        m_recording = false;
    }
    m_swapchains.visit([](Swapchain &chain) { chain.acquired = false; });
}

void D3D12CommandList::transitionBackbuffer(bool begin_pass) noexcept {
    if (m_enhanced_commands) {
        D3D12_TEXTURE_BARRIER barrier{};
        barrier.SyncBefore = begin_pass ? D3D12_BARRIER_SYNC_NONE : D3D12_BARRIER_SYNC_RENDER_TARGET;
        barrier.SyncAfter = begin_pass ? D3D12_BARRIER_SYNC_RENDER_TARGET : D3D12_BARRIER_SYNC_NONE;
        barrier.AccessBefore = begin_pass ? D3D12_BARRIER_ACCESS_NO_ACCESS : D3D12_BARRIER_ACCESS_RENDER_TARGET;
        barrier.AccessAfter = begin_pass ? D3D12_BARRIER_ACCESS_RENDER_TARGET : D3D12_BARRIER_ACCESS_NO_ACCESS;
        barrier.LayoutBefore = begin_pass ? D3D12_BARRIER_LAYOUT_PRESENT : D3D12_BARRIER_LAYOUT_RENDER_TARGET;
        barrier.LayoutAfter = begin_pass ? D3D12_BARRIER_LAYOUT_RENDER_TARGET : D3D12_BARRIER_LAYOUT_PRESENT;
        barrier.pResource = m_target;
        barrier.Subresources.IndexOrFirstMipLevel = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        D3D12_BARRIER_GROUP group{};
        group.Type = D3D12_BARRIER_TYPE_TEXTURE;
        group.NumBarriers = 1;
        group.pTextureBarriers = &barrier;
        m_enhanced_commands->Barrier(1, &group);
    } else {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {m_target, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                              begin_pass ? D3D12_RESOURCE_STATE_PRESENT : D3D12_RESOURCE_STATE_RENDER_TARGET,
                              begin_pass ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_PRESENT};
        m_commands->ResourceBarrier(1, &barrier);
    }
}

void D3D12CommandList::transition(Texture &texture, D3D12_RESOURCE_STATES state) noexcept {
    if (texture.pending == state)
        return;
    const auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(texture.resource.Get(), texture.pending, state);
    m_commands->ResourceBarrier(1, &barrier);
    texture.pending = state;
}

void D3D12CommandList::copyTexture(BufferHandle buffer, TextureHandle texture, bool upload) noexcept try {
    const std::lock_guard lock(m_device.m_mutex);
    const auto *b = m_device.m_buffers.get(buffer);
    auto *t = m_device.m_textures.get(texture);
    if (!b || !t) {
        m_error = DeviceError::InvalidHandle;
        return;
    }
    if (!m_device.m_recording || m_target) {
        m_error = DeviceError::InvalidState;
        return;
    }
    const auto desc = t->resource->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 row_bytes = 0, total = 0;
    m_device.m_runtime.device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, &row_bytes, &total);
    if (!has(t->desc.usage, upload ? TextureUsage::CopyDestination : TextureUsage::CopySource) ||
        (b->usage & (upload ? BufferUsage::CopySource : BufferUsage::CopyDestination)) == BufferUsage::None ||
        b->memory != (upload ? MemoryType::Upload : MemoryType::Readback) || b->size < row_bytes * desc.Height) {
        m_error = DeviceError::InvalidDescriptor;
        return;
    }
    auto *packed = b->allocation->GetResource();
    auto *aligned = packed;
    const UINT64 pitch = footprint.Footprint.RowPitch;
    // RHI rows are tightly packed. Keep padding private to the command list, including for readbacks.
    if (pitch != row_bytes && desc.Height > 1) {
        const auto native = CD3DX12_RESOURCE_DESC::Buffer(total);
        D3D12MA::ALLOCATION_DESC allocation{};
        allocation.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        auto &scratch = m_staging.emplace_back();
        const auto hr =
            m_device.m_runtime.allocator->CreateResource(&allocation, &native, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                         scratch.GetAddressOf(), IID_ID3D12Resource, nullptr);
        if (FAILED(hr)) {
            m_error = m_device.reportDeviceError(hr, "Allocate D3D12 row staging buffer");
            return;
        }
        aligned = scratch->GetResource();
    }
    const auto to_source = [&] {
        const auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(aligned, D3D12_RESOURCE_STATE_COPY_DEST,
                                                                  D3D12_RESOURCE_STATE_COPY_SOURCE);
        m_commands->ResourceBarrier(1, &barrier);
    };
    const CD3DX12_TEXTURE_COPY_LOCATION linear(aligned, footprint);
    const CD3DX12_TEXTURE_COPY_LOCATION image(t->resource.Get(), 0);
    if (upload) {
        if (aligned != packed) {
            for (UINT y = 0; y < desc.Height; ++y)
                m_commands->CopyBufferRegion(aligned, y * pitch, packed, y * row_bytes, row_bytes);
            to_source();
        }
        transition(*t, D3D12_RESOURCE_STATE_COPY_DEST);
        m_commands->CopyTextureRegion(&image, 0, 0, 0, &linear, nullptr);
    } else {
        transition(*t, D3D12_RESOURCE_STATE_COPY_SOURCE);
        m_commands->CopyTextureRegion(&linear, 0, 0, 0, &image, nullptr);
        if (aligned != packed) {
            to_source();
            for (UINT y = 0; y < desc.Height; ++y)
                m_commands->CopyBufferRegion(packed, y * row_bytes, aligned, y * pitch, row_bytes);
        }
    }
    if (has(t->desc.usage, TextureUsage::Sampled))
        transition(*t, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
} catch (const std::bad_alloc &) {
    m_error = DeviceError::OutOfMemory;
}

void D3D12CommandList::barrier(std::span<const BufferBarrier> buffers,
                               std::span<const TextureBarrier> textures) noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_device.m_recording || m_target) {
        m_error = DeviceError::InvalidState;
        return;
    }
    for (const auto &barrier : textures) {
        auto *texture = m_device.m_textures.get(barrier.texture);
        if (!texture || texture->chain.isValid()) {
            m_error = DeviceError::InvalidHandle;
            return;
        }
        const auto state = [&](TextureState requested) -> Result<D3D12_RESOURCE_STATES> {
            const auto usage = texture->desc.usage;
            switch (requested) {
            case TextureState::Sampled:
                if (has(usage, TextureUsage::Sampled))
                    return D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
                break;
            case TextureState::ColorAttachment:
                if (has(usage, TextureUsage::RenderTarget))
                    return D3D12_RESOURCE_STATE_RENDER_TARGET;
                break;
            case TextureState::DepthAttachment:
                if (has(usage, TextureUsage::DepthStencil))
                    return D3D12_RESOURCE_STATE_DEPTH_WRITE;
                break;
            case TextureState::CopySource:
                if (has(usage, TextureUsage::CopySource))
                    return D3D12_RESOURCE_STATE_COPY_SOURCE;
                break;
            case TextureState::CopyDestination:
                if (has(usage, TextureUsage::CopyDestination))
                    return D3D12_RESOURCE_STATE_COPY_DEST;
                break;
            default:
                break;
            }
            return invalid;
        };
        const auto after = state(barrier.after);
        if (!after || (barrier.before != TextureState::Undefined && state(barrier.before) != texture->pending)) {
            m_error = DeviceError::InvalidDescriptor;
            return;
        }
        transition(*texture, *after);
    }
    for (const auto &barrier : buffers) {
        const auto *buffer = m_device.m_buffers.get(barrier.buffer);
        if (!buffer) {
            m_error = DeviceError::InvalidHandle;
            return;
        }
        if (buffer->memory != MemoryType::GpuOnly || barrier.before == BufferState::Automatic ||
            barrier.after == BufferState::Automatic) {
            m_error = DeviceError::InvalidDescriptor;
            return;
        }
        const auto before = toBufferSync(barrier.before);
        const auto after = toBufferSync(barrier.after);
        auto *resource = buffer->allocation->GetResource();
        if (m_enhanced_commands) {
            const D3D12_BUFFER_BARRIER native{before.sync, after.sync, before.access, after.access,
                                              resource,    0,          UINT64_MAX};
            D3D12_BARRIER_GROUP group{};
            group.Type = D3D12_BARRIER_TYPE_BUFFER;
            group.NumBarriers = 1;
            group.pBufferBarriers = &native;
            m_enhanced_commands->Barrier(1, &group);
        } else if (before.legacy != after.legacy) {
            D3D12_RESOURCE_BARRIER native{};
            native.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            native.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before.legacy, after.legacy};
            m_commands->ResourceBarrier(1, &native);
        } else if (after.legacy == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            D3D12_RESOURCE_BARRIER native{};
            native.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            native.UAV.pResource = resource;
            m_commands->ResourceBarrier(1, &native);
        }
    }
}

void D3D12CommandList::beginRenderPass(const RenderPassBeginInfo &desc) noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_device.m_recording || m_target) {
        m_error = DeviceError::InvalidState;
        return;
    }
    auto *image = m_device.m_textures.get(desc.color_target);
    auto *depth = m_device.m_textures.get(desc.depth_target);
    if (!image || (desc.depth_target.isValid() && !depth)) {
        m_error = DeviceError::InvalidHandle;
        return;
    }
    const auto &color = image->desc;
    if (image->chain.isValid() != desc.present_after || !has(color.usage, TextureUsage::RenderTarget) ||
        (depth && (!has(depth->desc.usage, TextureUsage::DepthStencil) || depth->desc.width != color.width ||
                   depth->desc.height != color.height))) {
        m_error = DeviceError::InvalidDescriptor;
        return;
    }
    if (desc.present_after) {
        const auto *chain = m_device.m_swapchains.get(image->chain);
        if (!chain || !chain->acquired ||
            chain->images[chain->native->GetCurrentBackBufferIndex()] != desc.color_target) {
            m_error = DeviceError::InvalidState;
            return;
        }
    }
    m_target = image->resource.Get();
    m_target_format = color.format;
    m_color = desc.color_target;
    m_has_depth = depth != nullptr;
    m_indices = 0;
    m_vertex = {};
    if (desc.present_after) {
        transitionBackbuffer(true);
    } else {
        transition(*image, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    if (depth) {
        transition(*depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        m_commands->ClearDepthStencilView(depth->descriptor, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
    }
    m_commands->OMSetRenderTargets(1, &image->descriptor, TRUE, depth ? &depth->descriptor : nullptr);
    if (desc.clear)
        m_commands->ClearRenderTargetView(image->descriptor, desc.clear_color.data(), 0, nullptr);
    setViewport(0, 0, static_cast<float>(color.width), static_cast<float>(color.height));
    setScissor(0, 0, color.width, color.height);
}

void D3D12CommandList::endRenderPass() noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_device.m_recording || !m_target) {
        m_error = m_error.value_or(DeviceError::InvalidState);
        return;
    }
    auto &image = *m_device.m_textures.get(m_color);
    if (image.chain.isValid()) {
        transitionBackbuffer(false);
    } else if (has(image.desc.usage, TextureUsage::Sampled)) {
        transition(image, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }
    m_target = nullptr;
    m_bound_pipeline = false;
}

void D3D12CommandList::setViewport(float x, float y, float width, float height) noexcept {
    if (!m_target) {
        m_error = DeviceError::InvalidState;
        return;
    }
    const D3D12_VIEWPORT viewport{x, y, width, height, 0.0F, 1.0F};
    m_commands->RSSetViewports(1, &viewport);
}

void D3D12CommandList::setScissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) noexcept {
    const auto right = static_cast<std::int64_t>(x) + width;
    const auto bottom = static_cast<std::int64_t>(y) + height;
    if (!m_target || right > LONG_MAX || bottom > LONG_MAX) {
        m_error = DeviceError::InvalidState;
        return;
    }
    const D3D12_RECT rect{x, y, static_cast<LONG>(right), static_cast<LONG>(bottom)};
    m_commands->RSSetScissorRects(1, &rect);
}

void D3D12CommandList::bindGraphicsPipeline(GraphicsPipelineHandle handle,
                                            std::span<const BindGroupHandle> groups) noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    const auto *pipeline = m_device.m_pipelines.get(handle);
    if (!pipeline || !m_target || pipeline->color_format != m_target_format || pipeline->has_depth != m_has_depth ||
        groups.size() != static_cast<size_t>(pipeline->layout.group.isValid())) {
        m_error = m_error.value_or(pipeline ? DeviceError::InvalidState : DeviceError::InvalidHandle);
        return;
    }
    bindLayout(pipeline->layout, false);
    if (!groups.empty()) {
        if (auto bound = bindGroup(pipeline->layout, groups.front()); !bound) {
            m_error = bound.error();
            return;
        }
    }
    m_vertex.StrideInBytes = pipeline->stride;
    if (m_vertex.BufferLocation && pipeline->stride)
        m_commands->IASetVertexBuffers(0, 1, &m_vertex);
    m_commands->SetPipelineState(pipeline->state.Get());
    m_commands->IASetPrimitiveTopology(pipeline->topology);
    m_bound_pipeline = true;
    m_bound_compute = false;
}

Result<> D3D12CommandList::bindGroup(const Layout &layout, BindGroupHandle handle) noexcept {
    const auto *group = m_device.m_groups.get(handle);
    const auto *entries = m_device.m_entries.get(layout.group);
    if (!group || !entries)
        return stale;
    if (group->layout != layout.group)
        return invalid;
    ID3D12DescriptorHeap *heaps[]{m_device.m_view_heap.heap.Get(), m_device.m_sampler_heap.heap.Get()};
    m_commands->SetDescriptorHeaps(2, heaps);
    UINT root = layout.constants_size ? 1 : 0;
    for (size_t i = 0; i < entries->size(); ++i) {
        const auto &entry = group->entries[i];
        if ((*entries)[i].type == BindingType::UniformBuffer) {
            const auto *buffer = m_device.m_buffers.get(entry.buffer);
            if (!buffer)
                return stale;
            m_commands->SetGraphicsRootConstantBufferView(
                root++, buffer->allocation->GetResource()->GetGPUVirtualAddress() + entry.offset);
        } else {
            const auto *view = m_device.m_views.get(entry.texture_view);
            const auto *texture = view ? m_device.m_textures.get(*view) : nullptr;
            if (!texture || !m_device.m_samplers.contains(entry.sampler))
                return stale;
            if (texture->pending != D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE)
                return std::unexpected(DeviceError::InvalidState);
            m_commands->SetGraphicsRootDescriptorTable(root++, m_device.m_view_heap.gpu(entry.texture_view.getIndex()));
            m_commands->SetGraphicsRootDescriptorTable(root++, m_device.m_sampler_heap.gpu(entry.sampler.getIndex()));
        }
    }
    return {};
}

void D3D12CommandList::bindVertexBuffer(BufferHandle handle, std::uint64_t offset) noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    const auto *buffer = m_device.m_buffers.get(handle);
    if (!m_target || !buffer || buffer->memory == MemoryType::Readback ||
        (buffer->usage & BufferUsage::Vertex) == BufferUsage::None || offset >= buffer->size ||
        buffer->size - offset > UINT_MAX) {
        m_error = buffer ? DeviceError::InvalidDescriptor : DeviceError::InvalidHandle;
        return;
    }
    m_vertex.BufferLocation = buffer->allocation->GetResource()->GetGPUVirtualAddress() + offset;
    m_vertex.SizeInBytes = UINT(buffer->size - offset);
    if (m_vertex.StrideInBytes)
        m_commands->IASetVertexBuffers(0, 1, &m_vertex);
}

void D3D12CommandList::bindIndexBuffer(BufferHandle handle, std::uint64_t offset, bool index32) noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    const auto *buffer = m_device.m_buffers.get(handle);
    const UINT size = index32 ? 4 : 2;
    if (!m_target || !buffer || buffer->memory == MemoryType::Readback || offset % size ||
        (buffer->usage & BufferUsage::Index) == BufferUsage::None || offset >= buffer->size ||
        buffer->size - offset > UINT_MAX) {
        m_error = buffer ? DeviceError::InvalidDescriptor : DeviceError::InvalidHandle;
        return;
    }
    const D3D12_INDEX_BUFFER_VIEW view{buffer->allocation->GetResource()->GetGPUVirtualAddress() + offset,
                                       UINT(buffer->size - offset),
                                       index32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
    m_indices = view.SizeInBytes / size;
    m_commands->IASetIndexBuffer(&view);
}

void D3D12CommandList::drawIndexed(UINT count, UINT instances, UINT first, int base, UINT first_instance) noexcept {
    if (!m_target || !m_bound_pipeline || !m_indices || first > m_indices || count > m_indices - first ||
        (m_vertex.StrideInBytes && !m_vertex.BufferLocation)) {
        m_error = m_error.value_or(DeviceError::InvalidState);
        return;
    }
    m_commands->DrawIndexedInstanced(count, instances, first, base, first_instance);
}

void D3D12CommandList::bindLayout(const Layout &layout, bool compute) noexcept {
    if (layout.bindless) {
        ID3D12DescriptorHeap *heaps[]{m_device.m_bindless_heap.Get()};
        m_commands->SetDescriptorHeaps(1, heaps);
    }
    if (compute) {
        m_commands->SetComputeRootSignature(layout.signature.Get());
    } else {
        m_commands->SetGraphicsRootSignature(layout.signature.Get());
    }
    m_constants_size = layout.constants_size;
}

void D3D12CommandList::pushConstants(const void *data, std::uint32_t size) noexcept {
    if (m_error || size == 0) {
        return;
    }
    if (!data || size > m_constants_size || size % sizeof(UINT) != 0) {
        m_error = DeviceError::InvalidDescriptor;
        return;
    }
    if (m_target && m_bound_pipeline) {
        m_commands->SetGraphicsRoot32BitConstants(0, static_cast<UINT>(size / sizeof(UINT)), data, 0);
    } else if (!m_target && m_bound_compute) {
        m_commands->SetComputeRoot32BitConstants(0, static_cast<UINT>(size / sizeof(UINT)), data, 0);
    } else {
        m_error = DeviceError::InvalidState;
    }
}

std::expected<void, DeviceError> D3D12CommandList::bindComputePipeline(ComputePipelineHandle handle) noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_device.m_recording || m_target) {
        return std::unexpected(DeviceError::InvalidState);
    }
    const auto *pipeline = m_device.m_compute_pipelines.get(handle);
    if (!pipeline) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    bindLayout(pipeline->layout, true);
    m_commands->SetPipelineState(pipeline->state.Get());
    m_bound_compute = true;
    return {};
}

std::expected<void, DeviceError> D3D12CommandList::dispatch(std::uint32_t x, std::uint32_t y,
                                                            std::uint32_t z) noexcept {
    if (m_target || !m_bound_compute) {
        return std::unexpected(DeviceError::InvalidState);
    }
    constexpr std::uint32_t max_groups = D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
    if (x == 0 || x > max_groups || y == 0 || y > max_groups || z == 0 || z > max_groups) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    m_commands->Dispatch(x, y, z);
    return {};
}

std::expected<void, DeviceError> D3D12CommandList::drawIndirect(BufferHandle handle, std::uint64_t offset,
                                                                std::uint32_t count) noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_target || !m_bound_pipeline) {
        return std::unexpected(DeviceError::InvalidState);
    }
    const auto *buffer = m_device.m_buffers.get(handle);
    if (!buffer) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    const std::uint64_t bytes = static_cast<std::uint64_t>(count) * sizeof(DrawIndirectArguments);
    if (count == 0 || offset % sizeof(UINT) != 0 || offset > buffer->size || bytes > buffer->size - offset ||
        (buffer->usage & BufferUsage::Indirect) == BufferUsage::None) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    m_commands->ExecuteIndirect(m_device.m_draw_signature.Get(), count, buffer->allocation->GetResource(), offset,
                                nullptr, 0);
    return {};
}

void D3D12CommandList::copyBuffer(BufferHandle source, BufferHandle destination, std::uint64_t size) noexcept {
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_device.m_recording || m_target) {
        m_error = DeviceError::InvalidState;
        return;
    }
    const auto *from = m_device.m_buffers.get(source);
    const auto *to = m_device.m_buffers.get(destination);
    if (!from || !to) {
        m_error = DeviceError::InvalidHandle;
        return;
    }
    if (from == to || size == 0 || size > from->size || size > to->size ||
        (from->usage & BufferUsage::CopySource) == BufferUsage::None ||
        (to->usage & BufferUsage::CopyDestination) == BufferUsage::None) {
        m_error = DeviceError::InvalidDescriptor;
        return;
    }
    m_commands->CopyBufferRegion(to->allocation->GetResource(), 0, from->allocation->GetResource(), 0, size);
}

void D3D12CommandList::draw(std::uint32_t vertex_count, std::uint32_t instance_count, std::uint32_t first_vertex,
                            std::uint32_t first_instance) noexcept {
    if (!m_target || !m_bound_pipeline) {
        m_error = m_error.value_or(DeviceError::InvalidState);
        return;
    }
    if (m_vertex.StrideInBytes &&
        (UINT64(first_vertex) + vertex_count) * m_vertex.StrideInBytes > m_vertex.SizeInBytes) {
        m_error = DeviceError::InvalidDescriptor;
        return;
    }
    m_commands->DrawInstanced(vertex_count, instance_count, first_vertex, first_instance);
}

} // namespace
} // namespace star::rhi

#endif

namespace star::rhi {

std::expected<std::unique_ptr<Device>, DeviceError> createD3D12Device(const DeviceCreateInfo &create_info,
                                                                      bool enable_gpu_validation) {
#if defined(STAR_WITH_D3D12)
    auto runtime = createD3D12Runtime(create_info.enableValidation, enable_gpu_validation);
    if (!runtime) {
        const auto error = reportError(runtime.error().result, runtime.error().operation);
        return std::unexpected(error == DeviceError::OutOfMemory ? error : DeviceError::BackendUnavailable);
    }
    if (runtime->shader_model < D3D_SHADER_MODEL_6_6) {
        log::warning(k_log_category, "D3D12 adapter requires Shader Model 6.6");
        return std::unexpected(DeviceError::Unsupported);
    }
    try {
        auto device =
            std::make_unique<D3D12Device>(std::move(*runtime), static_cast<SDL_Window *>(create_info.native_window),
                                          create_info.enableValidation || enable_gpu_validation);
        if (const auto result = device->initialize(); !result) {
            return std::unexpected(result.error());
        }
        return device;
    } catch (const std::bad_alloc &) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
#else
    static_cast<void>(create_info);
    static_cast<void>(enable_gpu_validation);
    return std::unexpected(DeviceError::BackendUnavailable);
#endif
}

} // namespace star::rhi
