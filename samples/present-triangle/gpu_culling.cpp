#include "gpu_culling.hpp"

#include <array>

namespace star::sample {
namespace {

using namespace rhi;

struct CullCase {
    std::array<float, 4> sphere;
    bool visible;
};

constexpr std::array k_cases{
    CullCase{{0.0F, 0.0F, 0.5F, 0.25F}, true},  CullCase{{2.0F, 0.0F, 0.5F, 0.25F}, false},
    CullCase{{0.0F, -1.1F, 0.5F, 0.25F}, true}, CullCase{{0.0F, 0.0F, -1.0F, 0.25F}, false},
    CullCase{{0.0F, 0.0F, 1.1F, 0.25F}, true},  CullCase{{-2.0F, 0.0F, 0.5F, 0.25F}, false},
    CullCase{{0.0F, 2.0F, 0.5F, 0.25F}, false},
};
constexpr std::uint32_t k_workgroup_size = 64;
constexpr std::uint32_t k_draw_count = 67;
constexpr std::uint32_t k_vertex_count = 3;
constexpr std::uint64_t k_argument_bytes = k_draw_count * sizeof(DrawIndirectArguments);

struct CullConstants {
    std::uint32_t bounds_index;
    std::uint32_t draw_index;
    std::uint32_t draw_count;
    std::uint32_t vertex_count;
};

} // namespace

std::expected<GpuCullingPass, rhi::DeviceError> GpuCullingPass::create(rhi::Device &device,
                                                                       const rhi::ShaderModuleDesc &description) {
    if (!device.getCapabilities().supportsBindlessBuffers || !device.getCapabilities().supportsIndirectDraw) {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::array<std::array<float, 4>, k_draw_count> spheres{};
    for (std::size_t i = 0; i < spheres.size(); ++i) {
        spheres[i] = k_cases[i % k_cases.size()].sphere;
    }

    const auto upload =
        device.createBuffer({sizeof(spheres), BufferUsage::CopySource, MemoryType::Upload, "Cull bounds upload"});
    const auto bounds = device.createBuffer(
        {sizeof(spheres), BufferUsage::CopyDestination | BufferUsage::Storage, MemoryType::GpuOnly, "Cull bounds"});
    const auto arguments =
        device.createBuffer({k_argument_bytes, BufferUsage::Storage | BufferUsage::Indirect | BufferUsage::CopySource,
                             MemoryType::GpuOnly, "Cull commands"});
    const auto readback = device.createBuffer(
        {k_argument_bytes, BufferUsage::CopyDestination, MemoryType::Readback, "Cull commands readback"});
    if (!upload || !bounds || !arguments || !readback) {
        return std::unexpected(DeviceError::BackendFailure);
    }
    const auto bounds_index = device.getBufferDescriptorIndex(*bounds, BufferDescriptorAccess::ReadOnly);
    const auto draw_index = device.getBufferDescriptorIndex(*arguments, BufferDescriptorAccess::ReadWrite);
    if (!bounds_index || !draw_index) {
        return std::unexpected(DeviceError::BackendFailure);
    }
    const auto shader = device.createShaderModule(description);
    if (!shader) {
        return std::unexpected(shader.error());
    }
    const auto layout = device.createPipelineLayout({.bind_groups = {},
                                                     .push_constant_size = sizeof(CullConstants),
                                                     .debugName = "Cull root constants",
                                                     .bindless_buffers = true});
    if (!layout) {
        return std::unexpected(layout.error());
    }
    const auto pipeline = device.createComputePipeline({*layout, *shader, "Cull pipeline", {k_workgroup_size, 1, 1}});
    if (!pipeline) {
        return std::unexpected(pipeline.error());
    }
    if (const auto written = device.writeBuffer(*upload, std::as_bytes(std::span(spheres))); !written) {
        return std::unexpected(written.error());
    }
    const auto commands = device.beginCommandList(QueueType::Graphics);
    if (!commands) {
        return std::unexpected(commands.error());
    }
    const std::array to_copy{BufferBarrier{*bounds, BufferState::Common, BufferState::CopyDestination}};
    (*commands)->barrier(to_copy, {});
    (*commands)->copyBuffer(*upload, *bounds, sizeof(spheres));
    const std::array to_common{BufferBarrier{*bounds, BufferState::CopyDestination, BufferState::Common}};
    (*commands)->barrier(to_common, {});
    const std::array lists{*commands};
    if (const auto submitted = device.submit(QueueType::Graphics, lists, {}); !submitted) {
        return std::unexpected(submitted.error());
    }
    static_cast<void>(device.destroy(*upload));
    static_cast<void>(device.destroy(*shader));

    GpuCullingPass pass;
    pass.m_pipeline = *pipeline;
    pass.m_layout = *layout;
    pass.m_bounds = *bounds;
    pass.m_arguments = *arguments;
    pass.m_readback = *readback;
    pass.m_bounds_index = *bounds_index;
    pass.m_draw_index = *draw_index;
    return pass;
}

void GpuCullingPass::destroy(rhi::Device &device) const noexcept {
    static_cast<void>(device.destroy(m_pipeline));
    static_cast<void>(device.destroy(m_layout));
    static_cast<void>(device.destroy(m_bounds));
    static_cast<void>(device.destroy(m_arguments));
    static_cast<void>(device.destroy(m_readback));
}

std::expected<void, rhi::DeviceError> GpuCullingPass::cull(rhi::CommandList &commands) const {
    const std::array barriers{BufferBarrier{m_bounds, BufferState::Common, BufferState::ShaderRead},
                              BufferBarrier{m_arguments, BufferState::Common, BufferState::ShaderWrite}};
    commands.barrier(barriers, {});
    if (auto bound = commands.bindComputePipeline(m_pipeline); !bound) {
        return bound;
    }
    const CullConstants constants{m_bounds_index, m_draw_index, k_draw_count, k_vertex_count};
    commands.pushConstants(&constants, sizeof(constants));
    if (auto dispatched = commands.dispatch((k_draw_count + k_workgroup_size - 1) / k_workgroup_size, 1, 1);
        !dispatched) {
        return dispatched;
    }
    const std::array to_graphics{BufferBarrier{m_arguments, BufferState::ShaderWrite, BufferState::IndirectArgument},
                                 BufferBarrier{m_bounds, BufferState::ShaderRead, BufferState::Common}};
    commands.barrier(to_graphics, {});
    return {};
}

std::expected<void, rhi::DeviceError> GpuCullingPass::draw(rhi::CommandList &commands) const {
    return commands.drawIndirect(m_arguments, 0, k_draw_count);
}

void GpuCullingPass::copyArguments(rhi::CommandList &commands) const noexcept {
    const std::array to_copy{BufferBarrier{m_arguments, BufferState::IndirectArgument, BufferState::CopySource}};
    commands.barrier(to_copy, {});
    commands.copyBuffer(m_arguments, m_readback, k_argument_bytes);
    const std::array to_common{BufferBarrier{m_arguments, BufferState::CopySource, BufferState::Common}};
    commands.barrier(to_common, {});
}

std::expected<std::uint32_t, rhi::DeviceError> GpuCullingPass::verify(rhi::Device &device) const {
    std::array<DrawIndirectArguments, k_draw_count> output{};
    if (const auto read = device.readBuffer(m_readback, std::as_writable_bytes(std::span(output))); !read) {
        return std::unexpected(read.error());
    }
    std::uint32_t visible = 0;
    for (std::size_t i = 0; i < output.size(); ++i) {
        const auto &command = output[i];
        const auto expected_instances = k_cases[i % k_cases.size()].visible ? 1U : 0U;
        if (command.vertex_count != k_vertex_count || command.instance_count != expected_instances ||
            command.first_vertex != 0 || command.first_instance != 0) {
            return std::unexpected(DeviceError::BackendFailure);
        }
        visible += command.instance_count;
    }
    return visible;
}

} // namespace star::sample
