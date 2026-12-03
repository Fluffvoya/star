#include "box_painter.hpp"

#include "../sample_render.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstddef>

namespace star::sample::push_boxes {
namespace {

struct Vertex {
    math::Vec3 position;
    math::Vec3 normal;
};

struct Face {
    math::Vec3 normal;
    std::array<math::Vec3, 4> corners;
};

constexpr std::array<Face, 6> faces{{
    {{1, 0, 0}, {{{1, -1, -1}, {1, 1, -1}, {1, 1, 1}, {1, -1, 1}}}},
    {{-1, 0, 0}, {{{-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}, {-1, -1, -1}}}},
    {{0, 1, 0}, {{{-1, 1, 1}, {1, 1, 1}, {1, 1, -1}, {-1, 1, -1}}}},
    {{0, -1, 0}, {{{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}}}},
    {{0, 0, 1}, {{{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}}}},
    {{0, 0, -1}, {{{1, -1, -1}, {-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}}}},
}};

struct BoxConstants {
    glm::mat4 clip;
    std::array<glm::vec4, 3> normals;
    glm::vec4 color;
};

static_assert(sizeof(BoxConstants) == 128);

glm::vec3 toGlm(math::Vec3 v) { return {v.x, v.y, v.z}; }

template <class Handle> void release(rhi::Device &device, Handle handle) {
    if (handle.isValid()) {
        static_cast<void>(device.destroy(handle));
    }
}

} // namespace

BoxPainter::BoxPainter(rhi::Device &device, rhi::TextureFormat format, const std::filesystem::path &assets)
    : m_device(device) {
    const auto vert = loadShader(assets / "push-boxes-vertex.spv");
    const auto frag = loadShader(assets / "push-boxes-fragment.spv");
    m_vertex = require(device.createShaderModule({rhi::ShaderStage::Vertex, vert, "Push Boxes Vertex"}),
                       "Cannot create level vertex shader");
    m_fragment = require(device.createShaderModule({rhi::ShaderStage::Fragment, frag, "Push Boxes Fragment"}),
                         "Cannot create level fragment shader");
    m_layout = require(device.createPipelineLayout({{}, sizeof(BoxConstants), "Push Boxes Layout"}),
                       "Cannot create level pipeline layout");
    constexpr std::array attributes{rhi::VertexAttribute{0, rhi::VertexFormat::Float3, offsetof(Vertex, position)},
                                    rhi::VertexAttribute{1, rhi::VertexFormat::Float3, offsetof(Vertex, normal)}};
    const std::array vertices{rhi::VertexBufferLayout{sizeof(Vertex), attributes}};
    const std::array formats{format};
    m_pipeline = require(device.createGraphicsPipeline({.layout = m_layout,
                                                        .vertex_shader = m_vertex,
                                                        .fragment_shader = m_fragment,
                                                        .vertex_buffers = vertices,
                                                        .depth_test = true,
                                                        .depth_write = true,
                                                        .color_formats = formats,
                                                        .has_depth = true,
                                                        .debugName = "Push Boxes Pipeline"}),
                         "Cannot create level pipeline");
    std::array<Vertex, faces.size() * 4> cube{};
    std::array<std::uint32_t, faces.size() * 6> indices{};
    for (std::uint32_t face = 0; face < faces.size(); ++face) {
        const auto base = face * 4;
        for (std::size_t corner = 0; corner < 4; ++corner) {
            cube[base + corner] = {faces[face].corners[corner], faces[face].normal};
        }
        constexpr std::array pattern{0U, 1U, 2U, 0U, 2U, 3U};
        for (std::size_t index = 0; index < pattern.size(); ++index) {
            indices[face * pattern.size() + index] = base + pattern[index];
        }
    }
    m_vertices =
        require(device.createBuffer({sizeof(cube), rhi::BufferUsage::Vertex, rhi::MemoryType::Upload, "Box Vertices"}),
                "Cannot create cube vertices");
    m_indices =
        require(device.createBuffer({sizeof(indices), rhi::BufferUsage::Index, rhi::MemoryType::Upload, "Box Indices"}),
                "Cannot create cube indices");
    require(device.writeBuffer(m_vertices, std::as_bytes(std::span(cube))), "Cannot upload cube vertices");
    require(device.writeBuffer(m_indices, std::as_bytes(std::span(indices))), "Cannot upload cube indices");
}

BoxPainter::~BoxPainter() {
    release(m_device, m_depth);
    release(m_device, m_indices);
    release(m_device, m_vertices);
    release(m_device, m_pipeline);
    release(m_device, m_layout);
    release(m_device, m_fragment);
    release(m_device, m_vertex);
}

void BoxPainter::render(rhi::CommandList &commands, rhi::TextureHandle target, std::uint32_t width,
                        std::uint32_t height, math::Vec3 center, std::span<const Box> boxes) {
    if (width != m_width || height != m_height) {
        release(m_device, m_depth);
        m_depth = require(m_device.createTexture({.width = width,
                                                  .height = height,
                                                  .format = rhi::TextureFormat::D24UnormS8Uint,
                                                  .usage = rhi::TextureUsage::DepthStencil,
                                                  .debugName = "Push Boxes Depth"}),
                          "Cannot allocate level depth target");
        m_width = width;
        m_height = height;
    }
    auto projection =
        glm::perspectiveRH_ZO(math::pi / 3.0F, static_cast<float>(width) / static_cast<float>(height), 0.1F, 70.0F);
    projection[1][1] *= -1.0F;
    const auto focus = toGlm(center);
    const auto camera = glm::lookAtRH(focus + glm::vec3(-4.5F, 5.8F, 7.2F), focus, {0, 1, 0});
    const auto camera_clip = projection * camera;
    commands.beginRenderPass({.color_target = target,
                              .present_after = true,
                              .clear_color = {0.025F, 0.041F, 0.065F, 1.0F},
                              .debugName = "Push Boxes",
                              .depth_target = m_depth});
    commands.bindGraphicsPipeline(m_pipeline, {});
    commands.bindVertexBuffer(m_vertices);
    commands.bindIndexBuffer(m_indices);
    for (const auto &box : boxes) {
        const auto q = box.rotation;
        const auto rotation = glm::mat4_cast(glm::quat(q.w, q.x, q.y, q.z));
        const auto model =
            glm::scale(glm::translate(glm::mat4(1.0F), toGlm(box.position)) * rotation, toGlm(box.half_size));
        const BoxConstants constants{camera_clip * model,
                                     {rotation[0], rotation[1], rotation[2]},
                                     {box.color.x, box.color.y, box.color.z, 1.0F}};
        commands.pushConstants(&constants, sizeof(constants));
        commands.drawIndexed(36);
    }
    commands.endRenderPass();
}

} // namespace star::sample::push_boxes
