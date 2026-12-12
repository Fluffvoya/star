#pragma once

#include "asset/pak.hpp"
#include "asset/shader_variants.hpp"
#include "platform/window.hpp"
#include "renderer/render_scene.hpp"
#include "rhi/d3d12.hpp"
#include "rhi/metal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <stdexcept>

namespace star::game {

// The presentation RHI has no depth attachment. Submit triangles back to front.
class NativeScene final {
    struct Triangle {
        std::array<std::array<float, 4>, 3> position;
        std::array<std::array<float, 4>, 3> color;
    };
    struct Draw {
        Triangle vertices;
        rhi::GraphicsPipelineHandle pipeline;
        float depth = 0;
    };

    template <class T> static T checked(std::expected<T, rhi::DeviceError> result) {
        if (!result) {
            throw std::runtime_error("Native game renderer failed, RHI error " +
                                     std::to_string(static_cast<int>(result.error())));
        }
        return std::move(*result);
    }

    rhi::GraphicsPipelineHandle pipeline(MaterialRenderState state, Guid shader) {
        if (!shader.isValid() || !m_custom.contains(shader)) {
            shader = builtin_forward_shader;
        }
        // Lighting is evaluated per vertex and depth ordering on the CPU.
        state.shading = MaterialShadingModel::Lit;
        state.depth_test = false;
        if (const auto found = m_pipelines.find({shader, state}); found != m_pipelines.end()) {
            return found->second;
        }
        const std::array formats{m_info.format};
        auto handle = checked(m_device->createGraphicsPipeline(
            {.layout = m_layout,
             .vertex_shader = m_shaders[0],
             .fragment_shader = shader != builtin_forward_shader
                                    ? m_custom.at(shader)
                                    : m_shaders[state.blend == MaterialBlendMode::Masked ? 2 : 1],
             .vertex_buffers = {},
             .cull = state.double_sided ? rhi::CullMode::None : rhi::CullMode::Back,
             .blend = state.blend == MaterialBlendMode::Transparent ? rhi::BlendMode::Alpha : rhi::BlendMode::None,
             .color_formats = formats,
             .debugName = "Game scene"}));
        return m_pipelines.emplace(MaterialVariantKey{shader, state}, handle).first->second;
    }

    static MaterialRenderState stateOf(const StaticMeshPart &part) {
        if (!part.material) {
            return {.double_sided = true};
        }
        return {part.material->blend, part.material->shading, part.material->double_sided, true};
    }

  public:
    NativeScene(Window &window, const PakMounts &mounts, const renderer::RenderScene &scene) {
        const rhi::DeviceCreateInfo info{.native_window = window.getNativeHandle()};
#if defined(__APPLE__)
        m_device = checked(rhi::createMetalDevice(info));
        constexpr bool metal = true;
#else
        m_device = checked(rhi::createD3D12Device(info));
        constexpr bool metal = false;
#endif
        const auto [w, h] = window.getPixelSize();
        m_chain = checked(m_device->createSwapchain({.width = static_cast<std::uint32_t>(w),
                                                     .height = static_cast<std::uint32_t>(h),
                                                     .vsync = true,
                                                     .debugName = "Game window"}));
        m_info = checked(m_device->getSwapchainInfo(m_chain));
        for (std::size_t i = 0; i < m_shaders.size(); ++i) {
            const auto &shader = native_scene_shaders[i];
            const auto source = mounts.read(shader.guid);
            const auto *entry = mounts.find(shader.guid);
            if (!entry || entry->type != (metal ? "MSL" : "DXIL") || !source) {
                throw std::runtime_error("Missing native shader " + std::string(shader.filename));
            }
            m_shaders[i] = checked(m_device->createShaderModule(
                {.stage = i == 0 ? rhi::ShaderStage::Vertex : rhi::ShaderStage::Fragment,
                 .spirv = {},
                 .debugName = shader.filename,
                 .dxil = metal ? std::span<const std::byte>{} : std::span<const std::byte>(*source),
                 .msl = metal ? std::string_view(reinterpret_cast<const char *>(source->data()), source->size())
                              : std::string_view{},
                 .entry_point = i == 0 ? "vertexMain" : "fragmentMain"}));
        }
        m_layout = checked(m_device->createPipelineLayout(
            {.bind_groups = {}, .push_constant_size = sizeof(Triangle), .debugName = "Game triangles"}));
        const auto bytes = mounts.read(shader_variant_manifest_guid);
        if (!bytes) {
            throw std::runtime_error("Missing variant manifest");
        }
        const auto variants = readShaderVariants(*bytes);
        if (!variants) {
            throw std::runtime_error("Invalid variant manifest");
        }
        for (const auto &[shader, state] : *variants) {
            if (shader != builtin_forward_shader && !m_custom.contains(shader)) {
                const auto source = mounts.read(shader);
                const auto code = source ? fragmentCode(*source, true) : std::span<const std::byte>{};
                if (code.empty()) {
                    throw std::runtime_error("Missing custom native fragment");
                }
                m_custom.emplace(
                    shader,
                    checked(m_device->createShaderModule(
                        {.stage = rhi::ShaderStage::Fragment,
                         .spirv = {},
                         .debugName = "Custom fragment",
                         .dxil = metal ? std::span<const std::byte>{} : code,
                         .msl = metal ? std::string_view(reinterpret_cast<const char *>(code.data()), code.size())
                                      : std::string_view{},
                         .entry_point = "fragmentMain"})));
            }
            pipeline(state, shader);
        }
        for (std::size_t index = 0; index < scene.model.parts.size(); ++index) {
            const auto &part = scene.model.parts[index];
            const auto shader =
                index < scene.fragment_shaders.size() ? scene.fragment_shaders[index] : builtin_forward_shader;
            pipeline(stateOf(part), shader);
        }
    }

    ~NativeScene() {
        static_cast<void>(m_device->waitIdle());
        for (const auto &[state, handle] : m_pipelines) {
            static_cast<void>(m_device->destroy(handle));
        }
        static_cast<void>(m_device->destroy(m_layout));
        for (auto [id, shader] : m_custom) {
            static_cast<void>(m_device->destroy(shader));
        }
        for (auto shader : m_shaders) {
            static_cast<void>(m_device->destroy(shader));
        }
        static_cast<void>(m_device->destroy(m_chain));
    }

    auto pipelineCount() const { return m_pipelines.size(); }
    auto deviceName() const { return m_device->getDeviceName(); }

    void present(Window &window, const renderer::RenderScene &scene) {
        const auto [w, h] = window.getPixelSize();
        if (w <= 0 || h <= 0) {
            return;
        }
        const auto width = static_cast<std::uint32_t>(w);
        const auto height = static_cast<std::uint32_t>(h);
        if (width != m_info.width || height != m_info.height) {
            if (!m_device->resizeSwapchain(m_chain, width, height)) {
                throw std::runtime_error("Cannot resize game swapchain");
            }
            m_info = checked(m_device->getSwapchainInfo(m_chain));
        }
        const auto center = scene.bounds.center;
        const auto radius = std::max(scene.bounds.radius, 0.1F);
        const auto camera = scene.cameras.empty()
                                ? renderer::makeLookAtCamera(center + math::Vec3{0, 0, radius * 2.5F}, center,
                                                             {0, 1, 0}, math::pi / 3.0F, radius * 0.01F, radius * 6.0F)
                                : scene.cameras.front();
        const auto axis = [&](std::size_t i) {
            const auto &v = camera.world.columns[i];
            return math::Vec3{v.x, v.y, v.z};
        };
        const auto light = scene.directional_light.value_or(renderer::RenderDirectionalLight{});
        const float f = 1.0F / std::tan(camera.vertical_fov * 0.5F);
        const float aspect = static_cast<float>(w) / static_cast<float>(h);
        const float z = camera.far_plane / (camera.far_plane - camera.near_plane);
        std::vector<Draw> draws;
        for (std::size_t index = 0; index < scene.model.parts.size(); ++index) {
            const auto &part = scene.model.parts[index];
            const auto shader =
                index < scene.fragment_shaders.size() ? scene.fragment_shaders[index] : builtin_forward_shader;
            const auto handle = pipeline(stateOf(part), shader);
            const auto material = part.material.value_or(StaticPbrMaterial{});
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                Draw draw{{}, handle};
                for (std::size_t j = 0; j < 3; ++j) {
                    const auto &vertex = part.vertices.at(part.indices[i + j]);
                    const auto local = vertex.position - axis(3);
                    const auto depth = -math::dot(local, axis(2));
                    draw.depth += depth;
                    draw.vertices.position[j] = {math::dot(local, axis(0)) * f / aspect, math::dot(local, axis(1)) * f,
                                                 (depth - camera.near_plane) * z, depth};
                    auto color = material.base_color;
                    if (material.shading == MaterialShadingModel::Lit) {
                        const auto diffuse =
                            std::max(0.0F, math::dot(vertex.normal, math::normalize(light.direction))) *
                            light.intensity / math::pi;
                        color[0] *= 0.2F + diffuse * light.color.x;
                        color[1] *= 0.2F + diffuse * light.color.y;
                        color[2] *= 0.2F + diffuse * light.color.z;
                    }
                    if (material.blend == MaterialBlendMode::Masked) {
                        color[3] = color[3] >= material.alpha_cutoff ? 1.0F : 0.0F;
                    }
                    draw.vertices.color[j] = color;
                }
                draws.push_back(draw);
            }
        }
        std::stable_sort(draws.begin(), draws.end(), [](const Draw &a, const Draw &b) { return a.depth > b.depth; });
        m_device->beginFrame();
        const auto image = checked(m_device->acquireNextImage(m_chain));
        auto *commands = checked(m_device->beginCommandList(rhi::QueueType::Graphics));
        commands->beginRenderPass({.color_target = image,
                                   .present_after = true,
                                   .clear_color = {0.05F, 0.06F, 0.08F, 1.0F},
                                   .debugName = "Game scene"});
        for (const auto &draw : draws) {
            commands->bindGraphicsPipeline(draw.pipeline, {});
            commands->pushConstants(&draw.vertices, sizeof(Triangle));
            commands->draw(3);
        }
        commands->endRenderPass();
        const std::array lists{commands};
        checked(m_device->submit(rhi::QueueType::Graphics, lists, {}));
        const auto result = m_device->present(m_chain);
        m_device->endFrame();
        if (!result && result.error() != rhi::DeviceError::Outdated) {
            throw std::runtime_error("Native game presentation failed");
        }
    }

  private:
    std::unique_ptr<rhi::Device> m_device;
    rhi::SwapchainHandle m_chain;
    rhi::SwapchainInfo m_info;
    rhi::PipelineLayoutHandle m_layout;
    std::array<rhi::ShaderModuleHandle, 3> m_shaders;
    std::map<Guid, rhi::ShaderModuleHandle> m_custom;
    std::map<MaterialVariantKey, rhi::GraphicsPipelineHandle> m_pipelines;
};

} // namespace star::game
