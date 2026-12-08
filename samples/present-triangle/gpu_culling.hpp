#pragma once

#include "rhi/rhi.hpp"

namespace star::sample {

class GpuCullingPass {
  public:
    [[nodiscard]] static std::expected<GpuCullingPass, rhi::DeviceError> create(rhi::Device &device,
                                                                                std::span<const std::byte> shader);

    [[nodiscard]] std::expected<void, rhi::DeviceError> cull(rhi::CommandList &commands) const;
    [[nodiscard]] std::expected<void, rhi::DeviceError> draw(rhi::CommandList &commands) const;
    void copyArguments(rhi::CommandList &commands) const noexcept;
    [[nodiscard]] std::expected<std::uint32_t, rhi::DeviceError> verify(rhi::Device &device) const;

  private:
    rhi::ComputePipelineHandle m_pipeline;
    rhi::BufferHandle m_bounds;
    rhi::BufferHandle m_arguments;
    rhi::BufferHandle m_readback;
    std::uint32_t m_bounds_index = 0;
    std::uint32_t m_draw_index = 0;
};

} // namespace star::sample
