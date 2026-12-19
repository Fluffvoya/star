#pragma once

#include "../sample_content.hpp"
#include "core/math.hpp"
#include "rhi/rhi.hpp"

#include <filesystem>
struct SDL_Renderer;

namespace star::sample::push_boxes {

struct Box {
    math::Vec3 position;
    math::Vec3 half_size;
    math::Quat rotation;
    math::Vec3 color;
};

#if defined(STAR_PORTABLE_SAMPLES)
void renderBoxes(SDL_Renderer *renderer, float width, float height, math::Vec3 center, std::span<const Box> boxes);
#else
class BoxPainter {
  public:
    BoxPainter(rhi::Device &device, rhi::TextureFormat format, const SampleContent &assets);
    ~BoxPainter();
    BoxPainter(const BoxPainter &) = delete;
    BoxPainter &operator=(const BoxPainter &) = delete;

    void render(rhi::CommandList &commands, rhi::TextureHandle target, std::uint32_t width, std::uint32_t height,
                math::Vec3 center, std::span<const Box> boxes, bool present_after);

  private:
    rhi::Device &m_device;
    rhi::ShaderModuleHandle m_vertex;
    rhi::ShaderModuleHandle m_fragment;
    rhi::PipelineLayoutHandle m_layout;
    rhi::GraphicsPipelineHandle m_pipeline;
    rhi::BufferHandle m_vertices;
    rhi::BufferHandle m_indices;
    rhi::TextureHandle m_depth;
    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
};

#endif
} // namespace star::sample::push_boxes
