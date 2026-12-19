#pragma once

#include "rhi/rhi.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <vector>

namespace star {

// Replay a frame into a readable target. Swapchain images need not support transfer operations.
class Screenshot {
  public:
    explicit Screenshot(rhi::Device &device) : m_device(device) {}
    Screenshot(const Screenshot &) = delete;
    Screenshot &operator=(const Screenshot &) = delete;

    ~Screenshot() {
        if (m_readback.isValid()) {
            static_cast<void>(m_device.destroy(m_readback));
        }
        if (m_texture.isValid()) {
            static_cast<void>(m_device.destroy(m_texture));
        }
    }

    template <class Draw>
    [[nodiscard]] bool record(rhi::CommandList &commands, const rhi::SwapchainInfo &info, Draw &&draw) {
        const auto pixels = static_cast<std::uint64_t>(info.width) * info.height;
        if (m_texture.isValid() || !pixels || pixels > std::numeric_limits<std::size_t>::max() / 4 ||
            (info.format != rhi::TextureFormat::Rgba8Unorm && info.format != rhi::TextureFormat::Bgra8Unorm)) {
            return false;
        }
        const auto texture = m_device.createTexture(
            {.width = info.width,
             .height = info.height,
             .format = info.format,
             .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopySource,
             .debugName = "Screenshot"});
        if (!texture) {
            return false;
        }
        m_texture = *texture;
        const auto readback = m_device.createBuffer({.size = pixels * 4,
                                                     .usage = rhi::BufferUsage::CopyDestination,
                                                     .memory = rhi::MemoryType::Readback,
                                                     .debugName = "Screenshot Readback"});
        if (!readback) {
            return false;
        }
        m_readback = *readback;
        m_info = info;
        draw(m_texture);
        commands.copyTextureToBuffer(m_texture, m_readback);
        return true;
    }

    // Call only after successful submission of the recorded commands.
    [[nodiscard]] bool save(const std::filesystem::path &path) const {
        if (!m_readback.isValid()) {
            return false;
        }
        std::vector<std::byte> pixels(static_cast<std::size_t>(m_info.width) * m_info.height * 4);
        if (!m_device.readBuffer(m_readback, pixels)) {
            return false;
        }
        std::ofstream file(path, std::ios::binary);
        if (!file) {
            return false;
        }
        file << "P6\n" << m_info.width << " " << m_info.height << "\n255\n";
        const bool bgra = m_info.format == rhi::TextureFormat::Bgra8Unorm;
        std::vector<char> row(static_cast<std::size_t>(m_info.width) * 3);
        for (std::size_t y = 0; y < m_info.height; ++y) {
            for (std::size_t x = 0; x < m_info.width; ++x) {
                const auto source = (y * m_info.width + x) * 4;
                row[x * 3] = std::to_integer<char>(pixels[source + (bgra ? 2 : 0)]);
                row[x * 3 + 1] = std::to_integer<char>(pixels[source + 1]);
                row[x * 3 + 2] = std::to_integer<char>(pixels[source + (bgra ? 0 : 2)]);
            }
            file.write(row.data(), static_cast<std::streamsize>(row.size()));
        }
        file.close();
        return file.good();
    }

  private:
    rhi::Device &m_device;
    rhi::SwapchainInfo m_info;
    rhi::TextureHandle m_texture;
    rhi::BufferHandle m_readback;
};

} // namespace star
