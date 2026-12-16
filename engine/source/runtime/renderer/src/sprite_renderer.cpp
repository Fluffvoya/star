#include "renderer/sprite_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <new>
#include <utility>

namespace star::renderer {
namespace {

using rhi::DeviceError;

template <class Handle> void destroy(rhi::Device &device, Handle handle) {
    if (handle.isValid()) {
        static_cast<void>(device.destroy(handle));
    }
}

struct AtlasPage {
    rhi::Device &device;
    rhi::TextureHandle texture;
    rhi::TextureViewHandle view;
    rhi::BindGroupHandle group;

    explicit AtlasPage(rhi::Device &owner) : device(owner) {}

    ~AtlasPage() {
        destroy(device, group);
        destroy(device, view);
        destroy(device, texture);
    }
};

struct UploadBuffer {
    rhi::Device &device;
    rhi::BufferHandle handle;

    ~UploadBuffer() { destroy(device, handle); }
};

struct SpriteConstants {
    math::Vec2 scale;
    math::Vec2 bias;
};

static_assert(sizeof(SpriteConstants) == 16);

} // namespace

struct SpriteGeometry::Impl {
    rhi::Device &device;
    rhi::BufferHandle vertices;
    rhi::BufferHandle indices;
    std::vector<SpriteDraw> draws;

    explicit Impl(rhi::Device &owner) : device(owner) {}

    ~Impl() {
        destroy(device, indices);
        destroy(device, vertices);
    }
};

struct SpriteRenderer::Impl {
    rhi::Device &device;
    rhi::ShaderModuleHandle vertex;
    rhi::ShaderModuleHandle fragment;
    rhi::SamplerHandle sampler;
    rhi::BindGroupLayoutHandle group_layout;
    rhi::PipelineLayoutHandle layout;
    rhi::GraphicsPipelineHandle pipeline;
    std::vector<std::unique_ptr<AtlasPage>> pages;

    explicit Impl(rhi::Device &owner) : device(owner) {}

    ~Impl() {
        pages.clear();
        destroy(device, pipeline);
        destroy(device, layout);
        destroy(device, group_layout);
        destroy(device, sampler);
        destroy(device, fragment);
        destroy(device, vertex);
    }
};

SpriteGeometry::SpriteGeometry(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
SpriteGeometry::SpriteGeometry(SpriteGeometry &&) noexcept = default;
SpriteGeometry &SpriteGeometry::operator=(SpriteGeometry &&) noexcept = default;
SpriteGeometry::~SpriteGeometry() = default;

SpriteRenderer::SpriteRenderer(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
SpriteRenderer::SpriteRenderer(SpriteRenderer &&) noexcept = default;
SpriteRenderer &SpriteRenderer::operator=(SpriteRenderer &&) noexcept = default;
SpriteRenderer::~SpriteRenderer() = default;

std::expected<SpriteRenderer, DeviceError> SpriteRenderer::create(rhi::Device &device, rhi::TextureFormat target_format,
                                                                  std::span<const std::uint32_t> vertex_spirv,
                                                                  std::span<const std::uint32_t> fragment_spirv) {
    return create(device, target_format, vertex_spirv, fragment_spirv, rhi::FilterMode::Nearest);
}

std::expected<SpriteRenderer, DeviceError> SpriteRenderer::create(rhi::Device &device, rhi::TextureFormat target_format,
                                                                  std::span<const std::uint32_t> vertex_spirv,
                                                                  std::span<const std::uint32_t> fragment_spirv,
                                                                  rhi::FilterMode atlas_filter) {
    auto impl = std::unique_ptr<Impl>(new (std::nothrow) Impl(device));
    if (!impl) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    const auto vertex = device.createShaderModule(rhi::ShaderModuleDesc::fromWords(
        rhi::ShaderStage::Vertex, vertex_spirv, "Sprite Vertex", device.getCapabilities()));
    if (!vertex) {
        return std::unexpected(vertex.error());
    }
    impl->vertex = *vertex;
    const auto fragment = device.createShaderModule(rhi::ShaderModuleDesc::fromWords(
        rhi::ShaderStage::Fragment, fragment_spirv, "Sprite Fragment", device.getCapabilities()));
    if (!fragment) {
        return std::unexpected(fragment.error());
    }
    impl->fragment = *fragment;
    const auto sampler =
        device.createSampler({.min_filter = atlas_filter, .mag_filter = atlas_filter, .debugName = "Sprite Sampler"});
    if (!sampler) {
        return std::unexpected(sampler.error());
    }
    impl->sampler = *sampler;

    constexpr std::array entries{
        rhi::BindGroupLayoutEntry{0, rhi::BindingType::CombinedImageSampler, rhi::ShaderStage::Fragment}};
    const auto groups = device.createBindGroupLayout({entries, "Sprite Atlas Layout"});
    if (!groups) {
        return std::unexpected(groups.error());
    }
    impl->group_layout = *groups;
    const std::array layouts{*groups};
    const auto layout = device.createPipelineLayout({layouts, sizeof(SpriteConstants), "Sprite Pipeline Layout"});
    if (!layout) {
        return std::unexpected(layout.error());
    }
    impl->layout = *layout;

    constexpr std::array attributes{
        rhi::VertexAttribute{0, rhi::VertexFormat::Float2, offsetof(SpriteVertex, position)},
        rhi::VertexAttribute{1, rhi::VertexFormat::Float2, offsetof(SpriteVertex, uv)},
        rhi::VertexAttribute{2, rhi::VertexFormat::Float4, offsetof(SpriteVertex, tint)},
    };
    const std::array vertices{rhi::VertexBufferLayout{sizeof(SpriteVertex), attributes}};
    const std::array formats{target_format};
    const auto pipeline = device.createGraphicsPipeline({.layout = *layout,
                                                         .vertex_shader = *vertex,
                                                         .fragment_shader = *fragment,
                                                         .vertex_buffers = vertices,
                                                         .blend = rhi::BlendMode::Alpha,
                                                         .color_formats = formats,
                                                         .debugName = "Sprite Pipeline"});
    if (!pipeline) {
        return std::unexpected(pipeline.error());
    }
    impl->pipeline = *pipeline;
    return SpriteRenderer(std::move(impl));
}

std::expected<std::uint32_t, DeviceError> SpriteRenderer::addAtlas(std::uint32_t width, std::uint32_t height,
                                                                   std::span<const std::byte> pixels) {
    const auto area = static_cast<std::uint64_t>(width) * height;
    if (!m_impl || area == 0 || area > std::numeric_limits<std::size_t>::max() / 4 || pixels.size() != area * 4 ||
        m_impl->pages.size() >= std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    auto &device = m_impl->device;
    auto page = std::unique_ptr<AtlasPage>(new (std::nothrow) AtlasPage(device));
    if (!page) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    const auto texture = device.createTexture({.width = width,
                                               .height = height,
                                               .usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination,
                                               .debugName = "Sprite Atlas"});
    if (!texture) {
        return std::unexpected(texture.error());
    }
    page->texture = *texture;
    const auto view = device.createTextureView({*texture, "Sprite Atlas View"});
    if (!view) {
        return std::unexpected(view.error());
    }
    page->view = *view;
    const std::array entries{
        rhi::BindGroupEntry{.binding = 0, .texture_view = *view, .sampler = m_impl->sampler, .buffer = {}}};
    const auto group = device.createBindGroup({m_impl->group_layout, entries, "Sprite Atlas Bindings"});
    if (!group) {
        return std::unexpected(group.error());
    }
    page->group = *group;

    const auto staging = device.createBuffer(
        {pixels.size(), rhi::BufferUsage::CopySource, rhi::MemoryType::Upload, "Sprite Atlas Upload"});
    if (!staging) {
        return std::unexpected(staging.error());
    }
    const UploadBuffer upload{device, *staging};
    if (const auto written = device.writeBuffer(*staging, pixels); !written) {
        return std::unexpected(written.error());
    }
    const auto commands = device.beginCommandList(rhi::QueueType::Graphics);
    if (!commands) {
        return std::unexpected(commands.error());
    }
    (*commands)->copyBufferToTexture(*staging, *texture);
    const std::array lists{*commands};
    if (const auto submitted = device.submit(rhi::QueueType::Graphics, lists, {}); !submitted) {
        return std::unexpected(submitted.error());
    }
    try {
        const auto id = static_cast<std::uint32_t>(m_impl->pages.size());
        m_impl->pages.push_back(std::move(page));
        return id;
    } catch (const std::bad_alloc &) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
}

std::expected<SpriteGeometry, DeviceError> SpriteRenderer::upload(const SpriteMesh &mesh) {
    if (!m_impl || !std::ranges::all_of(mesh.indices, [&mesh](auto index) { return index < mesh.vertices.size(); })) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    std::size_t total_indices = 0;
    for (const auto &draw : mesh.draws) {
        if (draw.texture >= m_impl->pages.size() || draw.first_index != total_indices || draw.index_count == 0 ||
            draw.index_count % 3 != 0 || draw.index_count > mesh.indices.size() - total_indices) {
            return std::unexpected(DeviceError::InvalidDescriptor);
        }
        total_indices += draw.index_count;
    }
    if (total_indices != mesh.indices.size()) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    auto &device = m_impl->device;
    auto geometry = std::unique_ptr<SpriteGeometry::Impl>(new (std::nothrow) SpriteGeometry::Impl(device));
    if (!geometry) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    if (mesh.indices.empty()) {
        return SpriteGeometry(std::move(geometry));
    }
    try {
        geometry->draws = mesh.draws;
    } catch (const std::bad_alloc &) {
        return std::unexpected(DeviceError::OutOfMemory);
    }

    const auto vertices = std::as_bytes(std::span(mesh.vertices));
    const auto indices = std::as_bytes(std::span(mesh.indices));
    const auto vertex_buffer =
        device.createBuffer({vertices.size(), rhi::BufferUsage::Vertex, rhi::MemoryType::Upload, "Sprite Vertices"});
    if (!vertex_buffer) {
        return std::unexpected(vertex_buffer.error());
    }
    geometry->vertices = *vertex_buffer;
    if (const auto written = device.writeBuffer(*vertex_buffer, vertices); !written) {
        return std::unexpected(written.error());
    }
    const auto index_buffer =
        device.createBuffer({indices.size(), rhi::BufferUsage::Index, rhi::MemoryType::Upload, "Sprite Indices"});
    if (!index_buffer) {
        return std::unexpected(index_buffer.error());
    }
    geometry->indices = *index_buffer;
    if (const auto written = device.writeBuffer(*index_buffer, indices); !written) {
        return std::unexpected(written.error());
    }
    return SpriteGeometry(std::move(geometry));
}

std::expected<void, DeviceError> SpriteRenderer::draw(rhi::CommandList &commands, const SpriteGeometry &geometry,
                                                      SpriteView view, math::Vec2 offset) const {
    if (!m_impl || !geometry.m_impl || &m_impl->device != &geometry.m_impl->device || view.size.x <= 0.0F ||
        view.size.y <= 0.0F || !std::isfinite(view.size.x) || !std::isfinite(view.size.y)) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    const math::Vec2 scale{2.0F / view.size.x, 2.0F / view.size.y};
    const auto delta = offset - view.origin;
    const SpriteConstants constants{scale, {delta.x * scale.x - 1.0F, delta.y * scale.y - 1.0F}};
    if (!std::isfinite(constants.bias.x) || !std::isfinite(constants.bias.y)) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    if (!std::ranges::all_of(geometry.m_impl->draws,
                             [this](const auto &draw) { return draw.texture < m_impl->pages.size(); })) {
        return std::unexpected(DeviceError::InvalidDescriptor);
    }
    if (geometry.m_impl->draws.empty()) {
        return {};
    }
    commands.bindVertexBuffer(geometry.m_impl->vertices);
    commands.bindIndexBuffer(geometry.m_impl->indices);
    for (const auto &draw : geometry.m_impl->draws) {
        const std::array bindings{m_impl->pages[draw.texture]->group};
        commands.bindGraphicsPipeline(m_impl->pipeline, bindings);
        commands.pushConstants(&constants, sizeof(constants));
        commands.drawIndexed(draw.index_count, 1, draw.first_index);
    }
    return {};
}

} // namespace star::renderer
