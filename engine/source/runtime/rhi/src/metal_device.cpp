#include "rhi/metal.hpp"

#if defined(STAR_WITH_METAL)

#include "core/core.hpp"
#include "metal_surface.hpp"
#include "presentation_device.hpp"
#include "resource_pool.hpp"

#define NS_PRIVATE_IMPLEMENTATION
#define CA_PRIVATE_IMPLEMENTATION
#define MTL_PRIVATE_IMPLEMENTATION
#include <Foundation/Foundation.hpp>
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <variant>
#include <vector>

namespace star::rhi {
namespace {

const LogCategory k_log_category("RHI.Metal", LogLevel::Info);
constexpr std::uint32_t k_drawable_count = 3;

struct Shader {
    NS::SharedPtr<MTL::Function> function;
    ShaderStage stage;
};

struct Pipeline {
    NS::SharedPtr<MTL::RenderPipelineState> state;
    MTL::PrimitiveType topology;
    MTL::CullMode cull;
    TextureFormat format;
};

struct Swapchain {
    std::unique_ptr<void, decltype(&SDL_Metal_DestroyView)> view{nullptr, SDL_Metal_DestroyView};
    CA::MetalLayer *layer = nullptr;
    SDL_Window *window = nullptr;
    SwapchainInfo info;
    NS::SharedPtr<CA::MetalDrawable> drawable;
    TextureHandle image;
};

struct Backbuffer {
    NS::SharedPtr<MTL::Texture> texture;
    SwapchainHandle chain;
};

struct Buffer {
    NS::SharedPtr<MTL::Buffer> native;
    MemoryType memory;
    BufferUsage usage;
};

void reportMetalError(std::string_view operation, const NS::Error *error) noexcept {
    const auto *description = error ? error->localizedDescription() : nullptr;
    log::error(k_log_category, "{} failed: {}", operation, description ? description->utf8String() : "unknown error");
}

[[nodiscard]] MTL::PrimitiveType toMetalPrimitive(PrimitiveTopology topology) noexcept {
    switch (topology) {
    case PrimitiveTopology::TriangleList:
        return MTL::PrimitiveTypeTriangle;
    case PrimitiveTopology::TriangleStrip:
        return MTL::PrimitiveTypeTriangleStrip;
    case PrimitiveTopology::LineList:
        return MTL::PrimitiveTypeLine;
    }
    return MTL::PrimitiveTypeTriangle;
}

[[nodiscard]] MTL::CullMode toMetalCull(CullMode cull) noexcept {
    switch (cull) {
    case CullMode::None:
        return MTL::CullModeNone;
    case CullMode::Front:
        return MTL::CullModeFront;
    case CullMode::Back:
        return MTL::CullModeBack;
    }
    return MTL::CullModeNone;
}

class MetalDevice;

class MetalCommandList final : public PresentationCommandList {
  public:
    explicit MetalCommandList(MetalDevice &device) noexcept : m_device(device) {}
    void beginDebugMarker(std::string_view name) noexcept override;
    void endDebugMarker() noexcept override;
    void beginRenderPass(const RenderPassBeginInfo &description) noexcept override;
    void endRenderPass() noexcept override;
    void setViewport(float x, float y, float width, float height) noexcept override;
    void setScissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) noexcept override;
    void bindGraphicsPipeline(GraphicsPipelineHandle handle, std::span<const BindGroupHandle> groups) noexcept override;
    void draw(std::uint32_t vertex_count, std::uint32_t instance_count, std::uint32_t first_vertex,
              std::uint32_t first_instance) noexcept override;
    void copyBuffer(BufferHandle source, BufferHandle destination, std::uint64_t size) noexcept override;

  private:
    friend class MetalDevice;
    void discard() noexcept;

    MetalDevice &m_device;
    NS::SharedPtr<MTL::CommandBuffer> m_commands;
    NS::SharedPtr<MTL::RenderCommandEncoder> m_encoder;
    SwapchainHandle m_rendered_chain;
    TextureFormat m_target_format = TextureFormat::Bgra8Unorm;
    std::uint32_t m_target_width = 0;
    std::uint32_t m_target_height = 0;
    MTL::PrimitiveType m_topology = MTL::PrimitiveTypeTriangle;
    bool m_bound_pipeline = false;
    std::uint32_t m_debug_groups = 0;
};

class MetalDevice final : public PresentationDevice {
  public:
    using PresentationDevice::destroy;
    MetalDevice(NS::SharedPtr<MTL::Device> device, SDL_Window *window, bool validation);

    [[nodiscard]] bool initialize() noexcept;
    [[nodiscard]] const Capabilities &getCapabilities() const noexcept override { return m_capabilities; }
    [[nodiscard]] std::string_view getDeviceName() const noexcept override { return m_name; }
    [[nodiscard]] std::expected<BufferHandle, DeviceError> createBuffer(const BufferDesc &desc) override;
    [[nodiscard]] std::expected<void, DeviceError> writeBuffer(BufferHandle handle, std::span<const std::byte> data,
                                                               std::uint64_t offset) override;
    [[nodiscard]] std::expected<void, DeviceError> readBuffer(BufferHandle handle, std::span<std::byte> data,
                                                              std::uint64_t offset) override;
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
    [[nodiscard]] std::expected<void, DeviceError> destroy(ShaderModuleHandle handle) noexcept override {
        return erase(m_shaders, handle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(PipelineLayoutHandle handle) noexcept override {
        return erase(m_layouts, handle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(GraphicsPipelineHandle handle) noexcept override {
        return erase(m_pipelines, handle);
    }
    [[nodiscard]] std::expected<void, DeviceError> destroy(SwapchainHandle handle) noexcept override;
    [[nodiscard]] bool isAlive(TextureHandle handle) const noexcept override {
        const std::lock_guard lock(m_mutex);
        return m_backbuffers.contains(handle);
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
    friend class MetalCommandList;

    template <typename Resource, typename Handle>
    std::expected<void, DeviceError> erase(ResourcePool<Resource, Handle> &pool, Handle handle) noexcept {
        const std::lock_guard lock(m_mutex);
        if (m_list.m_commands) {
            return std::unexpected(DeviceError::InvalidState);
        }
        if (!pool.erase(handle)) {
            return std::unexpected(DeviceError::InvalidHandle);
        }
        return {};
    }

    [[nodiscard]] std::expected<void, DeviceError> complete(MTL::CommandBuffer &commands) noexcept;
    [[nodiscard]] NS::SharedPtr<MTL::Buffer> allocatePrivateBuffer(NS::UInteger size);
    void releaseDrawable(Swapchain &chain) noexcept;

    NS::SharedPtr<MTL::Device> m_device;
    NS::SharedPtr<MTL::CommandQueue> m_queue;
    NS::SharedPtr<MTL::BinaryArchive> m_archive;
    SDL_Window *m_window;
    Capabilities m_capabilities;
    std::string m_name;
    mutable std::mutex m_mutex;
    std::uint64_t m_submitted = 0;
    std::vector<NS::SharedPtr<MTL::Heap>> m_heaps;
    ResourcePool<Buffer, BufferHandle> m_buffers;
    ResourcePool<Swapchain, SwapchainHandle> m_swapchains;
    ResourcePool<Backbuffer, TextureHandle> m_backbuffers;
    ResourcePool<Shader, ShaderModuleHandle> m_shaders;
    ResourcePool<std::monostate, PipelineLayoutHandle> m_layouts;
    ResourcePool<Pipeline, GraphicsPipelineHandle> m_pipelines;
    MetalCommandList m_list{*this};
};

MetalDevice::MetalDevice(NS::SharedPtr<MTL::Device> device, SDL_Window *window, bool validation)
    : m_device(std::move(device)), m_window(window),
      m_capabilities{
          .supportsDebugMarkers = true, .supportsValidation = validation, .supportsPresentation = window != nullptr},
      m_name(m_device->name()->utf8String()) {}

bool MetalDevice::initialize() noexcept {
    m_queue = NS::TransferPtr(m_device->newCommandQueue());
    if (!m_queue) {
        return false;
    }
    const auto descriptor = NS::TransferPtr(MTL::BinaryArchiveDescriptor::alloc()->init());
    NS::Error *error = nullptr;
    m_archive = NS::TransferPtr(m_device->newBinaryArchive(descriptor.get(), &error));
    if (!m_archive) {
        log::warning(k_log_category, "Metal binary archive unavailable");
    }
    return true;
}

NS::SharedPtr<MTL::Buffer> MetalDevice::allocatePrivateBuffer(NS::UInteger size) {
    constexpr auto options =
        static_cast<MTL::ResourceOptions>(MTL::ResourceStorageModePrivate | MTL::ResourceHazardTrackingModeTracked);
    const auto requirement = m_device->heapBufferSizeAndAlign(size, options);
    for (const auto &heap : m_heaps) {
        if (heap->maxAvailableSize(requirement.align) >= requirement.size) {
            auto buffer = NS::TransferPtr(heap->newBuffer(size, options));
            if (buffer) {
                return buffer;
            }
        }
    }
    const auto descriptor = NS::TransferPtr(MTL::HeapDescriptor::alloc()->init());
    constexpr NS::UInteger chunk_size = 16U * 1024U * 1024U;
    descriptor->setSize(std::max(chunk_size, requirement.size));
    descriptor->setStorageMode(MTL::StorageModePrivate);
    descriptor->setHazardTrackingMode(MTL::HazardTrackingModeTracked);
    auto heap = NS::TransferPtr(m_device->newHeap(descriptor.get()));
    if (!heap) {
        return {};
    }
    auto buffer = NS::TransferPtr(heap->newBuffer(size, options));
    if (buffer) {
        m_heaps.push_back(std::move(heap));
    }
    return buffer;
}

std::expected<BufferHandle, DeviceError> MetalDevice::createBuffer(const BufferDesc &desc) {
    if (desc.size == 0 || desc.size > m_device->maxBufferLength() || desc.usage == BufferUsage::None) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    try {
        const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        const std::lock_guard lock(m_mutex);
        const auto size = static_cast<NS::UInteger>(desc.size);
        auto buffer = desc.memory == MemoryType::GpuOnly
                          ? allocatePrivateBuffer(size)
                          : NS::TransferPtr(m_device->newBuffer(size, MTL::ResourceStorageModeShared));
        if (!buffer) {
            return std::unexpected(DeviceError::OutOfMemory);
        }
        if (!desc.debugName.empty()) {
            const std::string label(desc.debugName);
            buffer->setLabel(NS::String::string(label.c_str(), NS::UTF8StringEncoding));
        }
        return m_buffers.emplace(Buffer{std::move(buffer), desc.memory, desc.usage});
    } catch (const std::bad_alloc &) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
}

std::expected<void, DeviceError> MetalDevice::writeBuffer(BufferHandle handle, std::span<const std::byte> data,
                                                          std::uint64_t offset) {
    const std::lock_guard lock(m_mutex);
    const auto *buffer = m_buffers.get(handle);
    if (!buffer) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (buffer->memory != MemoryType::Upload) {
        return std::unexpected(DeviceError::Unsupported);
    }
    if (offset > buffer->native->length() || data.size() > buffer->native->length() - offset) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    if (!data.empty()) {
        std::memcpy(static_cast<std::byte *>(buffer->native->contents()) + offset, data.data(), data.size());
    }
    return {};
}

std::expected<void, DeviceError> MetalDevice::readBuffer(BufferHandle handle, std::span<std::byte> data,
                                                         std::uint64_t offset) {
    const std::lock_guard lock(m_mutex);
    const auto *buffer = m_buffers.get(handle);
    if (!buffer) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (buffer->memory != MemoryType::Readback) {
        return std::unexpected(DeviceError::Unsupported);
    }
    if (offset > buffer->native->length() || data.size() > buffer->native->length() - offset) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    if (!data.empty()) {
        std::memcpy(data.data(), static_cast<const std::byte *>(buffer->native->contents()) + offset, data.size());
    }
    return {};
}

std::expected<ShaderModuleHandle, DeviceError> MetalDevice::createShaderModule(const ShaderModuleDesc &desc) {
    if (desc.msl.empty() || desc.entry_point.empty() || desc.msl.contains('\0') || desc.entry_point.contains('\0')) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    try {
        const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        const std::string source(desc.msl);
        const std::string entry(desc.entry_point);
        auto *source_string = NS::String::string(source.c_str(), NS::UTF8StringEncoding);
        auto *entry_string = NS::String::string(entry.c_str(), NS::UTF8StringEncoding);
        if (!source_string || !entry_string) {
            return std::unexpected(DeviceError::InvalidDescriptor);
        }
        NS::Error *error = nullptr;
        const auto library = NS::TransferPtr(m_device->newLibrary(source_string, nullptr, &error));
        if (!library) {
            reportMetalError(desc.debugName, error);
            return std::unexpected(DeviceError::InvalidDescriptor);
        }
        auto function = NS::TransferPtr(library->newFunction(entry_string));
        const auto type = desc.stage == ShaderStage::Vertex     ? MTL::FunctionTypeVertex
                          : desc.stage == ShaderStage::Fragment ? MTL::FunctionTypeFragment
                                                                : MTL::FunctionTypeKernel;
        if (!function || function->functionType() != type) {
            log::error(k_log_category, "Missing Metal shader entry {} ({})", desc.entry_point, desc.debugName);
            return std::unexpected(DeviceError::InvalidDescriptor);
        }
        const std::lock_guard lock(m_mutex);
        return m_shaders.emplace(Shader{std::move(function), desc.stage});
    } catch (const std::bad_alloc &) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
}

std::expected<PipelineLayoutHandle, DeviceError> MetalDevice::createPipelineLayout(const PipelineLayoutDesc &desc) {
    if (!desc.bind_groups.empty() || desc.push_constant_size != 0) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const std::lock_guard lock(m_mutex);
    return m_layouts.emplace({});
}

std::expected<GraphicsPipelineHandle, DeviceError>
MetalDevice::createGraphicsPipeline(const GraphicsPipelineDesc &desc) {
    if (desc.color_formats.size() != 1 || !desc.vertex_buffers.empty() || desc.has_depth || desc.depth_test ||
        desc.depth_write || desc.blend != BlendMode::None) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const auto format = desc.color_formats.front();
    if (format != TextureFormat::Bgra8Unorm && format != TextureFormat::Rgba8Unorm) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const std::lock_guard lock(m_mutex);
    const auto *vertex = m_shaders.get(desc.vertex_shader);
    const auto *fragment = m_shaders.get(desc.fragment_shader);
    if (!m_layouts.contains(desc.layout) || !vertex || !fragment) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (vertex->stage != ShaderStage::Vertex || fragment->stage != ShaderStage::Fragment) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }

    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const auto descriptor = NS::TransferPtr(MTL::RenderPipelineDescriptor::alloc()->init());
    descriptor->setVertexFunction(vertex->function.get());
    descriptor->setFragmentFunction(fragment->function.get());
    descriptor->colorAttachments()->object(0)->setPixelFormat(
        format == TextureFormat::Bgra8Unorm ? MTL::PixelFormatBGRA8Unorm : MTL::PixelFormatRGBA8Unorm);
    descriptor->setInputPrimitiveTopology(desc.topology == PrimitiveTopology::LineList
                                              ? MTL::PrimitiveTopologyClassLine
                                              : MTL::PrimitiveTopologyClassTriangle);
    NS::Error *error = nullptr;
    if (m_archive && m_archive->addRenderPipelineFunctions(descriptor.get(), &error)) {
        descriptor->setBinaryArchives(NS::Array::array(m_archive.get()));
    }
    error = nullptr;
    auto pipeline = NS::TransferPtr(m_device->newRenderPipelineState(descriptor.get(), &error));
    if (!pipeline && m_archive) {
        descriptor->setBinaryArchives(nullptr);
        error = nullptr;
        pipeline = NS::TransferPtr(m_device->newRenderPipelineState(descriptor.get(), &error));
    }
    if (!pipeline) {
        reportMetalError(desc.debugName, error);
        return std::unexpected(DeviceError::BackendFailure);
    }
    return m_pipelines.emplace(
        Pipeline{std::move(pipeline), toMetalPrimitive(desc.topology), toMetalCull(desc.cull), format});
}

std::expected<SwapchainHandle, DeviceError> MetalDevice::createSwapchain(const SwapchainDesc &desc) {
    if (!SDL_IsMainThread()) {
        return std::unexpected(DeviceError::InvalidState);
    }
    if (desc.width == 0 || desc.height == 0) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    auto *window = desc.native_window ? static_cast<SDL_Window *>(desc.native_window) : m_window;
    if (!window) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const std::lock_guard lock(m_mutex);
    bool existing = false;
    m_swapchains.visit([&](const Swapchain &chain) { existing |= chain.window == window; });
    if (existing) {
        return std::unexpected(DeviceError::InvalidState);
    }
    Swapchain chain;
    chain.view.reset(SDL_Metal_CreateView(window));
    if (!chain.view) {
        log::error(k_log_category, "SDL Metal view unavailable: {}", SDL_GetError());
        return std::unexpected(DeviceError::BackendFailure);
    }
    chain.layer = configureMetalLayer(chain.view.get(), desc.vsync, k_drawable_count);
    if (!chain.layer) {
        return std::unexpected(DeviceError::BackendFailure);
    }
    chain.window = window;
    chain.info = {desc.width, desc.height, TextureFormat::Bgra8Unorm, k_drawable_count};
    chain.layer->setDevice(m_device.get());
    chain.layer->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
    chain.layer->setFramebufferOnly(true);
    chain.layer->setDrawableSize(CGSizeMake(desc.width, desc.height));
    return m_swapchains.emplace(std::move(chain));
}

std::expected<SwapchainInfo, DeviceError> MetalDevice::getSwapchainInfo(SwapchainHandle handle) const {
    const std::lock_guard lock(m_mutex);
    const auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    return chain->info;
}

std::expected<TextureHandle, DeviceError> MetalDevice::acquireNextImage(SwapchainHandle handle) {
    if (!SDL_IsMainThread()) {
        return std::unexpected(DeviceError::InvalidState);
    }
    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const std::lock_guard lock(m_mutex);
    auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (chain->drawable || m_list.m_commands) {
        return std::unexpected(DeviceError::InvalidState);
    }
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(chain->window, &width, &height) || width <= 0 || height <= 0 ||
        static_cast<std::uint32_t>(width) != chain->info.width ||
        static_cast<std::uint32_t>(height) != chain->info.height) {
        return std::unexpected(DeviceError::Outdated);
    }
    const auto drawable = NS::RetainPtr(chain->layer->nextDrawable());
    if (!drawable || drawable->texture()->width() != chain->info.width ||
        drawable->texture()->height() != chain->info.height) {
        return std::unexpected(DeviceError::Outdated);
    }
    const auto image = m_backbuffers.emplace(Backbuffer{NS::RetainPtr(drawable->texture()), handle});
    if (image) {
        chain->drawable = drawable;
        chain->image = *image;
    }
    return image;
}

std::expected<void, DeviceError> MetalDevice::resizeSwapchain(SwapchainHandle handle, std::uint32_t width,
                                                              std::uint32_t height) {
    if (!SDL_IsMainThread()) {
        return std::unexpected(DeviceError::InvalidState);
    }
    if (width == 0 || height == 0) {
        return std::unexpected(DeviceError::Outdated);
    }
    const std::lock_guard lock(m_mutex);
    auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (chain->drawable || m_list.m_commands) {
        return std::unexpected(DeviceError::InvalidState);
    }
    chain->layer->setDrawableSize(CGSizeMake(width, height));
    chain->info.width = width;
    chain->info.height = height;
    return {};
}

void MetalDevice::releaseDrawable(Swapchain &chain) noexcept {
    static_cast<void>(m_backbuffers.erase(chain.image));
    chain.image = {};
    chain.drawable.reset();
}

std::expected<void, DeviceError> MetalDevice::destroy(SwapchainHandle handle) noexcept {
    if (!SDL_IsMainThread()) {
        return std::unexpected(DeviceError::InvalidState);
    }
    const std::lock_guard lock(m_mutex);
    auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (m_list.m_commands) {
        return std::unexpected(DeviceError::InvalidState);
    }
    releaseDrawable(*chain);
    static_cast<void>(m_swapchains.erase(handle));
    return {};
}

std::expected<void, DeviceError> MetalDevice::present(SwapchainHandle handle) {
    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const std::lock_guard lock(m_mutex);
    auto *chain = m_swapchains.get(handle);
    if (!chain) {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    if (!chain->drawable || m_list.m_commands) {
        return std::unexpected(DeviceError::InvalidState);
    }
    auto *commands = m_queue->commandBuffer();
    if (!commands) {
        releaseDrawable(*chain);
        return std::unexpected(DeviceError::BackendFailure);
    }
    commands->presentDrawable(chain->drawable.get());
    auto result = complete(*commands);
    releaseDrawable(*chain);
    return result;
}

std::expected<void, DeviceError> MetalDevice::complete(MTL::CommandBuffer &commands) noexcept {
    commands.commit();
    commands.waitUntilCompleted();
    if (commands.status() != MTL::CommandBufferStatusCompleted) {
        reportMetalError("Complete Metal command buffer", commands.error());
        return std::unexpected(DeviceError::BackendFailure);
    }
    return {};
}

std::expected<CommandList *, DeviceError> MetalDevice::beginCommandList(QueueType queue) {
    if (queue != QueueType::Graphics) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const std::lock_guard lock(m_mutex);
    if (m_list.m_commands) {
        return std::unexpected(DeviceError::InvalidState);
    }
    m_list.m_commands = NS::RetainPtr(m_queue->commandBuffer());
    if (!m_list.m_commands) {
        return std::unexpected(DeviceError::BackendFailure);
    }
    m_list.resetError();
    return &m_list;
}

std::expected<SubmitToken, DeviceError> MetalDevice::submit(QueueType queue, std::span<CommandList *const> lists,
                                                            std::span<const SyncPoint> waits) {
    if (queue != QueueType::Graphics || lists.size() != 1) {
        return std::unexpected(DeviceError::Unsupported);
    }
    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const std::lock_guard lock(m_mutex);
    if (lists.front() != &m_list || !m_list.m_commands) {
        return std::unexpected(DeviceError::InvalidState);
    }
    if (std::ranges::any_of(waits, [this](const auto &point) { return point.token.value > m_submitted; })) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    if (const auto error = m_list.getError()) {
        m_list.discard();
        return std::unexpected(*error);
    }
    if (m_list.m_encoder) {
        m_list.discard();
        return std::unexpected(DeviceError::InvalidState);
    }
    auto result = complete(*m_list.m_commands.get());
    m_list.discard();
    if (!result) {
        return std::unexpected(result.error());
    }
    return SubmitToken{++m_submitted};
}

void MetalDevice::endFrame() noexcept {
    const std::lock_guard lock(m_mutex);
    m_list.discard();
    m_swapchains.visit([this](Swapchain &chain) { releaseDrawable(chain); });
}

std::expected<void, DeviceError> MetalDevice::waitIdle() noexcept {
    // Both submission and presentation wait for their command buffers.
    const std::lock_guard lock(m_mutex);
    return {};
}

void MetalCommandList::discard() noexcept {
    if (m_encoder) {
        m_encoder->endEncoding();
        m_encoder.reset();
    }
    m_commands.reset();
    m_rendered_chain = {};
    m_bound_pipeline = false;
    m_debug_groups = 0;
}

void MetalCommandList::beginDebugMarker(std::string_view name) noexcept {
    if (!m_commands) {
        return;
    }
    try {
        const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        const std::string label(name);
        auto *label_string = NS::String::string(label.c_str(), NS::UTF8StringEncoding);
        m_commands->pushDebugGroup(label_string ? label_string : NS::String::string());
        ++m_debug_groups;
    } catch (const std::bad_alloc &) {
        m_error = DeviceError::OutOfMemory;
    }
}

void MetalCommandList::endDebugMarker() noexcept {
    if (m_commands && m_debug_groups > 0) {
        m_commands->popDebugGroup();
        --m_debug_groups;
    }
}

void MetalCommandList::beginRenderPass(const RenderPassBeginInfo &desc) noexcept {
    if (!desc.present_after || desc.depth_target.isValid()) {
        m_error = DeviceError::Unsupported;
        return;
    }
    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_commands || m_encoder || m_rendered_chain.isValid()) {
        m_error = DeviceError::InvalidState;
        return;
    }
    const auto *image = m_device.m_backbuffers.get(desc.color_target);
    if (!image) {
        m_error = DeviceError::InvalidHandle;
        return;
    }
    const auto *chain = m_device.m_swapchains.get(image->chain);
    auto *pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto *color = pass->colorAttachments()->object(0);
    color->setTexture(image->texture.get());
    color->setLoadAction(desc.clear ? MTL::LoadActionClear : MTL::LoadActionDontCare);
    color->setStoreAction(MTL::StoreActionStore);
    color->setClearColor(
        MTL::ClearColor::Make(desc.clear_color[0], desc.clear_color[1], desc.clear_color[2], desc.clear_color[3]));
    m_encoder = NS::RetainPtr(m_commands->renderCommandEncoder(pass));
    if (!m_encoder) {
        m_error = DeviceError::BackendFailure;
        return;
    }
    m_rendered_chain = image->chain;
    m_target_format = chain->info.format;
    m_target_width = chain->info.width;
    m_target_height = chain->info.height;
    setViewport(0.0F, 0.0F, static_cast<float>(m_target_width), static_cast<float>(m_target_height));
    setScissor(0, 0, m_target_width, m_target_height);
}

void MetalCommandList::endRenderPass() noexcept {
    if (!m_encoder) {
        m_error = m_error.value_or(DeviceError::InvalidState);
        return;
    }
    m_encoder->endEncoding();
    m_encoder.reset();
    m_bound_pipeline = false;
}

void MetalCommandList::setViewport(float x, float y, float width, float height) noexcept {
    if (!m_encoder || width <= 0.0F || height <= 0.0F) {
        m_error = DeviceError::InvalidState;
        return;
    }
    m_encoder->setViewport({x, y, width, height, 0.0, 1.0});
}

void MetalCommandList::setScissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) noexcept {
    if (!m_encoder || x < 0 || y < 0 || static_cast<std::uint64_t>(x) + width > m_target_width ||
        static_cast<std::uint64_t>(y) + height > m_target_height) {
        m_error = DeviceError::InvalidState;
        return;
    }
    m_encoder->setScissorRect({static_cast<NS::UInteger>(x), static_cast<NS::UInteger>(y), width, height});
}

void MetalCommandList::bindGraphicsPipeline(GraphicsPipelineHandle handle,
                                            std::span<const BindGroupHandle> groups) noexcept {
    if (!groups.empty()) {
        m_error = DeviceError::Unsupported;
        return;
    }
    const std::lock_guard lock(m_device.m_mutex);
    const auto *pipeline = m_device.m_pipelines.get(handle);
    if (!pipeline || !m_encoder || pipeline->format != m_target_format) {
        m_error = m_error.value_or(pipeline ? DeviceError::InvalidState : DeviceError::InvalidHandle);
        return;
    }
    m_encoder->setRenderPipelineState(pipeline->state.get());
    m_encoder->setCullMode(pipeline->cull);
    m_topology = pipeline->topology;
    m_bound_pipeline = true;
}

void MetalCommandList::draw(std::uint32_t vertex_count, std::uint32_t instance_count, std::uint32_t first_vertex,
                            std::uint32_t first_instance) noexcept {
    if (!m_encoder || !m_bound_pipeline) {
        m_error = m_error.value_or(DeviceError::InvalidState);
        return;
    }
    m_encoder->drawPrimitives(m_topology, first_vertex, vertex_count, instance_count, first_instance);
}

void MetalCommandList::copyBuffer(BufferHandle source, BufferHandle destination, std::uint64_t size) noexcept {
    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const std::lock_guard lock(m_device.m_mutex);
    if (!m_commands || m_encoder) {
        m_error = DeviceError::InvalidState;
        return;
    }
    const auto *from = m_device.m_buffers.get(source);
    const auto *to = m_device.m_buffers.get(destination);
    if (!from || !to) {
        m_error = DeviceError::InvalidHandle;
        return;
    }
    if (source == destination || size == 0 || size > from->native->length() || size > to->native->length() ||
        (from->usage & BufferUsage::CopySource) == BufferUsage::None ||
        (to->usage & BufferUsage::CopyDestination) == BufferUsage::None) {
        m_error = DeviceError::InvalidDescriptor;
        return;
    }
    auto *encoder = m_commands->blitCommandEncoder();
    if (!encoder) {
        m_error = DeviceError::BackendFailure;
        return;
    }
    encoder->copyFromBuffer(from->native.get(), 0, to->native.get(), 0, static_cast<NS::UInteger>(size));
    encoder->endEncoding();
}

} // namespace
} // namespace star::rhi

#endif

namespace star::rhi {

std::expected<std::unique_ptr<Device>, DeviceError> createMetalDevice(const DeviceCreateInfo &create_info) {
#if defined(STAR_WITH_METAL)
    const auto *debug_layer = std::getenv("MTL_DEBUG_LAYER");
    const bool validation = debug_layer && std::string_view(debug_layer) == "1";
    if (create_info.enableValidation && !validation) {
        log::error(k_log_category, "Set MTL_DEBUG_LAYER=1 before starting the process to enable Metal validation");
        return std::unexpected(DeviceError::BackendUnavailable);
    }
    const auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto native = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    if (!native) {
        return std::unexpected(DeviceError::BackendUnavailable);
    }
    try {
        auto device = std::make_unique<MetalDevice>(std::move(native),
                                                    static_cast<SDL_Window *>(create_info.native_window), validation);
        if (!device->initialize()) {
            return std::unexpected(DeviceError::BackendFailure);
        }
        return device;
    } catch (const std::bad_alloc &) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
#else
    static_cast<void>(create_info);
    return std::unexpected(DeviceError::BackendUnavailable);
#endif
}

} // namespace star::rhi
