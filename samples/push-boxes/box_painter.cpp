#include "box_painter.hpp"

#include "../sample_render.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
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

#if defined(STAR_PORTABLE_SAMPLES)
void renderBoxes(SDL_Renderer *renderer, float width, float height, math::Vec3 center, std::span<const Box> boxes) {
    struct Quad {
        std::array<SDL_Vertex, 4> vertices;
        float depth = 0;
    };
    std::vector<Quad> quads;
    const auto focus = toGlm(center);
    const glm::vec3 direction = glm::normalize(glm::vec3(-4.5F, 5.8F, 7.2F));
    const auto view = glm::lookAtRH(focus + direction * 20.0F, focus, {0, 1, 0});
    const float scale = std::min(width / 15.0F, height / 8.0F);
    for (const auto &box : boxes) {
        const auto &q = box.rotation;
        const auto rotation = glm::mat4_cast(glm::quat(q.w, q.x, q.y, q.z));
        const auto transform =
            view * glm::scale(glm::translate(glm::mat4(1.0F), toGlm(box.position)) * rotation, toGlm(box.half_size));
        for (const auto &face : faces) {
            const auto normal = glm::mat3(rotation) * toGlm(face.normal);
            if (glm::dot(normal, direction) <= 0.0F) {
                continue;
            }
            const auto tint =
                toGlm(box.color) *
                (0.55F + 0.45F * std::max(0.0F, glm::dot(normal, glm::normalize(glm::vec3(-0.4F, 1.0F, 0.3F)))));
            Quad quad{};
            for (std::size_t i = 0; i < 4; ++i) {
                const auto point = transform * glm::vec4(toGlm(face.corners[i]), 1);
                quad.vertices[i] = {
                    {width * 0.5F + point.x * scale, height * 0.5F - point.y * scale}, {tint.x, tint.y, tint.z, 1}, {}};
                quad.depth += point.z;
            }
            if (box.position.y < 0.0F) {
                quad.depth -= 100;
            }
            quads.push_back(quad);
        }
    }
    std::ranges::stable_sort(quads, {}, &Quad::depth);
    constexpr int indices[] = {0, 1, 2, 0, 2, 3};
    for (const auto &quad : quads) {
        if (!SDL_RenderGeometry(renderer, nullptr, quad.vertices.data(), 4, indices, 6)) {
            throw std::runtime_error(SDL_GetError());
        }
    }
}
#else
// Test the support vertex of the local unit cube against each clip plane.
static bool outsideFrustum(const glm::mat4 &clip) {
    const auto rows = glm::transpose(clip);
    const auto outside = [](glm::vec4 plane) {
        return plane.w + std::abs(plane.x) + std::abs(plane.y) + std::abs(plane.z) < 0.0F;
    };
    return outside(rows[3] + rows[0]) || outside(rows[3] - rows[0]) || outside(rows[3] + rows[1]) ||
           outside(rows[3] - rows[1]) || outside(rows[2]) || outside(rows[3] - rows[2]);
}

BoxPainter::BoxPainter(rhi::Device &device, rhi::TextureFormat format, const SampleContent &assets) : m_device(device) {
    const auto vert =
        assets.shader(device.getCapabilities().supportsDxbc ? "push-boxes-vertex.dxbc" : "push-boxes-vertex.spv");
    const auto frag =
        assets.shader(device.getCapabilities().supportsDxbc ? "push-boxes-fragment.dxbc" : "push-boxes-fragment.spv");
    m_vertex = require(device.createShaderModule(rhi::ShaderModuleDesc::fromWords(
                           rhi::ShaderStage::Vertex, vert, "Push Boxes Vertex", device.getCapabilities())),
                       "Cannot create level vertex shader");
    m_fragment = require(device.createShaderModule(rhi::ShaderModuleDesc::fromWords(
                             rhi::ShaderStage::Fragment, frag, "Push Boxes Fragment", device.getCapabilities())),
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
                        std::uint32_t height, math::Vec3 center, std::span<const Box> boxes, bool present_after) {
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
                              .present_after = present_after,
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
        const auto clip = camera_clip * model;
        if (outsideFrustum(clip)) {
            continue;
        }
        const BoxConstants constants{
            clip, {rotation[0], rotation[1], rotation[2]}, {box.color.x, box.color.y, box.color.z, 1.0F}};
        commands.pushConstants(&constants, sizeof(constants));
        commands.drawIndexed(36);
    }
    commands.endRenderPass();
}

#endif
} // namespace star::sample::push_boxes
