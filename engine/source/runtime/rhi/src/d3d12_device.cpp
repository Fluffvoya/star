#include "rhi/d3d12.hpp"

#if defined(STAR_WITH_D3D12)

#include "core/core.hpp"
#include "d3d12_runtime.hpp"
#include "resource_pool.hpp"

#include <SDL3/SDL_video.h>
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

struct Shader {
    ShaderStage stage;
    std::vector<std::byte> bytecode;
};

struct Pipeline {
    ComPtr<ID3D12PipelineState> state;
    ComPtr<ID3D12RootSignature> root_signature;
    D3D12_PRIMITIVE_TOPOLOGY topology;
    TextureFormat color_format;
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

struct Backbuffer {
    ComPtr<ID3D12Resource> resource;
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor;
    SwapchainHandle chain;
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

class D3D12Device;

class D3D12CommandList final : public CommandList {
  public:
    explicit D3D12CommandList(D3D12Device &device) noexcept : m_device(device) {}

    void barrier(std::span<const BufferBarrier> buffers, std::span<const TextureBarrier> textures) noexcept override {
        if (!buffers.empty() || !textures.empty()) {
            m_error = DeviceError::Unsupported;
        }
    }
    void beginDebugMarker(std::string_view) noexcept override {}
    void endDebugMarker() noexcept override {}
    void writeTimestamp(std::uint32_t) noexcept override { m_error = DeviceError::Unsupported; }
    void beginRenderPass(const RenderPassBeginInfo &description) noexcept override;
    void endRenderPass() noexcept override;
    void setViewport(float x, float y, float width, float height) noexcept override;
    void setScissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) noexcept override;
    void bindGraphicsPipeline(GraphicsPipelineHandle pipeline,
                              std::span<const BindGroupHandle> groups) noexcept override;
    void pushConstants(const void *, std::uint32_t size) noexcept override {
        if (size != 0) {
            m_error = DeviceError::Unsupported;
        }
    }
    void bindVertexBuffer(BufferHandle, std::uint64_t) noexcept override { m_error = DeviceError::Unsupported; }
    void bindIndexBuffer(BufferHandle, std::uint64_t, bool) noexcept override { m_error = DeviceError::Unsupported; }
    void draw(std::uint32_t vertex_count, std::uint32_t instance_count, std::uint32_t first_vertex,
              std::uint32_t first_instance) noexcept override;
    void drawIndexed(std::uint32_t, std::uint32_t, std::uint32_t, std::int32_t, std::uint32_t) noexcept override {
        m_error = DeviceError::Unsupported;
    }
    void copyBufferToTexture(BufferHandle, TextureHandle) noexcept override { m_error = DeviceError::Unsupported; }
    void copyTextureToBuffer(TextureHandle, BufferHandle) noexcept override { m_error = DeviceError::Unsupported; }
    void copyBuffer(BufferHandle, BufferHandle, std::uint64_t) noexcept override { m_error = DeviceError::Unsupported; }

  private:
    friend class D3D12Device;
    void transitionBackbuffer(bool begin_pass) noexcept;

    D3D12Device &m_device;
    ComPtr<ID3D12CommandAllocator> m_allocator;
    ComPtr<ID3D12GraphicsCommandList> m_commands;
    ComPtr<ID3D12GraphicsCommandList7> m_enhanced_commands;
    ID3D12Resource *m_target = nullptr;
    SwapchainHandle m_rendered_chain;
    TextureFormat m_target_format = TextureFormat::Bgra8Unorm;
    bool m_bound_pipeline = false;
    std::optional<DeviceError> m_error;
};

class D3D12Device final : public Device {
  public:
    explicit D3D12Device(D3D12Runtime runtime, SDL_Window *window, bool validation);
    ~D3D12Device() override { static_cast<void>(waitIdle()); }
    [[nodiscard]] std::expected<void, DeviceError> initialize();

    [[nodiscard]] const Capabilities &getCapabilities() const noexcept override { return m_capabilities; }
    [[nodiscard]] std::string_view getDeviceName() const noexcept override { return m_name; }
    [[nodiscard]] std::expected<BufferHandle, DeviceError> createBuffer(const BufferDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    [[nodiscard]] std::expected<TextureHandle, DeviceError> createTexture(const TextureDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    [[nodiscard]] std::expected<void, DeviceError> writeBuffer(BufferHandle, std::span<const std::byte>,
                                                               std::uint64_t) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    [[nodiscard]] std::expected<void, DeviceError> readBuffer(BufferHandle, std::span<std::byte>,
                                                              std::uint64_t) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    [[nodiscard]] std::expected<ShaderModuleHandle, DeviceError>
    createShaderModule(const ShaderModuleDesc &desc) override;
    [[nodiscard]] std::expected<SamplerHandle, DeviceError> createSampler(const SamplerDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    [[nodiscard]] std::expected<TextureViewHandle, DeviceError> createTextureView(const TextureViewDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    [[nodiscard]] std::expected<BindGroupLayoutHandle, DeviceError>
    createBindGroupLayout(const BindGroupLayoutDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    [[nodiscard]] std::expected<PipelineLayoutHandle, DeviceError>
    createPipelineLayout(const PipelineLayoutDesc &desc) override;
    [[nodiscard]] std::expected<BindGroupHandle, DeviceError> createBindGroup(const BindGroupDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    [[nodiscard]] std::expected<GraphicsPipelineHandle, DeviceError>
    createGraphicsPipeline(const GraphicsPipelineDesc &desc) override;
    [[nodiscard]] std::expected<void, DeviceError> destroy(BufferHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(TextureHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(ShaderModuleHandle shader) noexcept override {
        return erase(m_shaders, shader);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(SamplerHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(TextureViewHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(BindGroupLayoutHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(PipelineLayoutHandle layout) noexcept override {
        return erase(m_layouts, layout);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(BindGroupHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(GraphicsPipelineHandle pipeline) noexcept override {
        return erase(m_pipelines, pipeline);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(SwapchainHandle handle) noexcept override;
    [[nodiscard]] bool isAlive(BufferHandle) const noexcept override { return false; }
    [[nodiscard]] bool isAlive(TextureHandle texture) const noexcept override {
        const std::lock_guard lock(m_mutex);
        return m_backbuffers.contains(texture);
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

    D3D12Runtime m_runtime;
    SDL_Window *m_window;
    Capabilities m_capabilities;
    std::string m_name;
    mutable std::mutex m_mutex;
    ComPtr<ID3D12CommandQueue> m_queue;
    ComPtr<ID3D12Fence> m_fence;
    std::uint64_t m_submitted = 0;
    bool m_recording = false;
    bool m_queue_failed = false;
    ResourcePool<Swapchain, SwapchainHandle> m_swapchains;
    ResourcePool<Backbuffer, TextureHandle> m_backbuffers;
    ResourcePool<Shader, ShaderModuleHandle> m_shaders;
    ResourcePool<ComPtr<ID3D12RootSignature>, PipelineLayoutHandle> m_layouts;
    ResourcePool<Pipeline, GraphicsPipelineHandle> m_pipelines;
    D3D12CommandList m_list{*this};
};

D3D12Device::D3D12Device(D3D12Runtime runtime, SDL_Window *window, bool validation)
    : m_runtime(std::move(runtime)), m_window(window),
      m_capabilities{.supportsValidation = validation, .supportsPresentation = window != nullptr} {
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
    return {};
}

std::expected<ShaderModuleHandle, DeviceError> D3D12Device::createShaderModule(const ShaderModuleDesc &desc) {
    constexpr char signature[] = "DXBC";
    if (desc.dxil.size() < 32 || std::memcmp(desc.dxil.data(), signature, sizeof(signature) - 1) != 0) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    try {
        const std::lock_guard lock(m_mutex);
        return m_shaders.emplace(Shader{desc.stage, {desc.dxil.begin(), desc.dxil.end()}});
    } catch (const std::bad_alloc &) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
}

std::expected<PipelineLayoutHandle, DeviceError> D3D12Device::createPipelineLayout(const PipelineLayoutDesc &desc) {
    if (!desc.bind_groups.empty() || desc.push_constant_size != 0) {
        return std::unexpected(DeviceError::Unsupported);
    }
    D3D12_ROOT_SIGNATURE_DESC signature{};
    signature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> bytecode;
    ComPtr<ID3DBlob> errors;
    auto result = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, bytecode.GetAddressOf(),
                                              errors.GetAddressOf());
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Serialize root signature"));
    }
    ComPtr<ID3D12RootSignature> layout;
    result = m_runtime.device->CreateRootSignature(0, bytecode->GetBufferPointer(), bytecode->GetBufferSize(),
                                                   IID_ID3D12RootSignature,
                                                   reinterpret_cast<void **>(layout.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(reportError(result, "Create root signature"));
    }
    const std::lock_guard lock(m_mutex);
    return m_layouts.emplace(std::move(layout));
}

std::expected<GraphicsPipelineHandle, DeviceError>
D3D12Device::createGraphicsPipeline(const GraphicsPipelineDesc &desc) {
    if (desc.color_formats.size() != 1 || !desc.vertex_buffers.empty() || desc.has_depth || desc.depth_test ||
        desc.depth_write || desc.blend != BlendMode::None) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const auto color = desc.color_formats.front();
    if (color != TextureFormat::Rgba8Unorm && color != TextureFormat::Bgra8Unorm) {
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
    native.pRootSignature = layout->Get();
    native.VS = {vertex->bytecode.data(), vertex->bytecode.size()};
    native.PS = {pixel->bytecode.data(), pixel->bytecode.size()};
    native.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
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
    Pipeline pipeline{{}, *layout, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, color};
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

std::expected<void, DeviceError> D3D12Device::createBackbuffers(SwapchainHandle handle, Swapchain &chain) noexcept {
    const auto stride = m_runtime.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor{};
#if defined(_MSC_VER)
    descriptor = chain.render_targets->GetCPUDescriptorHandleForHeapStart();
#else
    chain.render_targets->GetCPUDescriptorHandleForHeapStart(&descriptor);
#endif
    for (UINT index = 0; index < k_image_count; ++index) {
        Backbuffer image{{}, descriptor, handle};
        const auto result = chain.native->GetBuffer(index, IID_ID3D12Resource,
                                                    reinterpret_cast<void **>(image.resource.GetAddressOf()));
        if (FAILED(result)) {
            releaseBackbuffers(chain);
            return std::unexpected(reportDeviceError(result, "Get swapchain resource"));
        }
        m_runtime.device->CreateRenderTargetView(image.resource.Get(), nullptr, descriptor);
        const auto texture = m_backbuffers.emplace(std::move(image));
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
        static_cast<void>(m_backbuffers.erase(image));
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
    m_list.m_error.reset();
    m_list.m_target = nullptr;
    m_list.m_rendered_chain = {};
    m_list.m_bound_pipeline = false;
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
        m_list.m_enhanced_commands.Reset();
        m_list.m_commands.Reset();
        return std::unexpected(reportDeviceError(result, "Close command list"));
    }
    if (m_list.m_error) {
        return std::unexpected(*m_list.m_error);
    }
    if (m_list.m_target) {
        return std::unexpected(DeviceError::InvalidState);
    }
    ID3D12CommandList *native[]{m_list.m_commands.Get()};
    m_queue->ExecuteCommandLists(1, native);
    if (auto waited = waitForQueue(); !waited) {
        return std::unexpected(waited.error());
    }
    return SubmitToken{m_submitted};
}

void D3D12Device::endFrame() noexcept {
    const std::lock_guard lock(m_mutex);
    if (m_recording) {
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

void D3D12CommandList::beginRenderPass(const RenderPassBeginInfo &desc) noexcept {
    if (!desc.present_after || desc.depth_target.isValid()) {
        m_error = DeviceError::Unsupported;
        return;
    }
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_device.m_recording || m_target || m_rendered_chain.isValid()) {
        m_error = DeviceError::InvalidState;
        return;
    }
    const auto *image = m_device.m_backbuffers.get(desc.color_target);
    if (!image) {
        m_error = DeviceError::InvalidHandle;
        return;
    }
    const auto *chain = m_device.m_swapchains.get(image->chain);
    if (!chain || !chain->acquired || chain->images[chain->native->GetCurrentBackBufferIndex()] != desc.color_target) {
        m_error = DeviceError::InvalidState;
        return;
    }
    m_target = image->resource.Get();
    m_target_format = chain->info.format;
    m_rendered_chain = image->chain;
    transitionBackbuffer(true);
    m_commands->OMSetRenderTargets(1, &image->descriptor, TRUE, nullptr);
    if (desc.clear) {
        m_commands->ClearRenderTargetView(image->descriptor, desc.clear_color.data(), 0, nullptr);
    }
    setViewport(0.0F, 0.0F, static_cast<float>(chain->info.width), static_cast<float>(chain->info.height));
    setScissor(0, 0, chain->info.width, chain->info.height);
}

void D3D12CommandList::endRenderPass() noexcept {
    if (!m_target) {
        m_error = m_error.value_or(DeviceError::InvalidState);
        return;
    }
    transitionBackbuffer(false);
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
    if (!groups.empty()) {
        m_error = DeviceError::Unsupported;
        return;
    }
    const std::lock_guard lock(m_device.m_mutex);
    const auto *pipeline = m_device.m_pipelines.get(handle);
    if (!pipeline || !m_target || pipeline->color_format != m_target_format) {
        m_error = m_error.value_or(pipeline ? DeviceError::InvalidState : DeviceError::InvalidHandle);
        return;
    }
    m_commands->SetGraphicsRootSignature(pipeline->root_signature.Get());
    m_commands->SetPipelineState(pipeline->state.Get());
    m_commands->IASetPrimitiveTopology(pipeline->topology);
    m_bound_pipeline = true;
}

void D3D12CommandList::draw(std::uint32_t vertex_count, std::uint32_t instance_count, std::uint32_t first_vertex,
                            std::uint32_t first_instance) noexcept {
    if (!m_target || !m_bound_pipeline) {
        m_error = m_error.value_or(DeviceError::InvalidState);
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
