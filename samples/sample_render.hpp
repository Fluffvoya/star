#pragma once

#include "../engine/source/programs/common/screenshot.hpp"
#include "../engine/source/programs/common/window_renderer.hpp"
#include "platform/window.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace star::sample {

template <class T, class Error> T require(std::expected<T, Error> result, const char *message) {
    if (!result) {
        throw std::runtime_error(message);
    }
    return std::move(*result);
}

template <class Error> void require(std::expected<void, Error> result, const char *message) {
    if (!result) {
        throw std::runtime_error(message);
    }
}

inline std::vector<std::uint32_t> loadShader(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(stream.tellg());
    if (size <= 0 || size % sizeof(std::uint32_t) != 0) {
        throw std::runtime_error("Invalid SPIR-V file: " + path.string());
    }
    std::vector<std::uint32_t> words(static_cast<std::size_t>(size) / sizeof(std::uint32_t));
    stream.seekg(0);
    stream.read(reinterpret_cast<char *>(words.data()), size);
    if (!stream) {
        throw std::runtime_error("Failed to read SPIR-V file: " + path.string());
    }
    return words;
}

class SampleSurface {
  public:
    SampleSurface(const WindowDescriptor &descriptor, bool validation, std::string_view request = "--vulkan") {
        auto renderer = openRenderer(descriptor, validation, request);
        if (!renderer)
            throw std::runtime_error("No compatible sample renderer");
        m_window = std::move(renderer->window);
        m_device = std::move(renderer->device);
        m_swapchain = renderer->chain;
        m_info = renderer->info;
    }

    ~SampleSurface() {
        static_cast<void>(m_device->waitIdle());
        static_cast<void>(m_device->destroy(m_swapchain));
    }

    Window &window() const { return *m_window; }
    rhi::Device &device() const { return *m_device; }
    rhi::TextureFormat colorFormat() const { return m_info.format; }

    template <class Record> bool render(Record &&record) {
        return render(nullptr, [&](auto &commands, auto target, auto width, auto height, bool) {
            record(commands, target, width, height);
        });
    }

    template <class Record> bool render(const std::filesystem::path *screenshot, Record &&record) {
        const auto [width, height] = m_window->getPixelSize();
        if (width <= 0 || height <= 0) {
            return false;
        }
        const auto pixel_width = static_cast<std::uint32_t>(width);
        const auto pixel_height = static_cast<std::uint32_t>(height);
        if (m_info.width != pixel_width || m_info.height != pixel_height || m_outdated) {
            require(m_device->resizeSwapchain(m_swapchain, pixel_width, pixel_height), "Swapchain resize failed");
            const auto info =
                require(m_device->getSwapchainInfo(m_swapchain), "Swapchain format unavailable after resize");
            if (info.format != m_info.format) {
                throw std::runtime_error("Swapchain format changed during resize");
            }
            m_info = info;
            m_outdated = false;
        }

        Screenshot capture(*m_device);
        m_device->beginFrame();
        struct EndFrame {
            rhi::Device &device;
            ~EndFrame() { device.endFrame(); }
        } frame{*m_device};
        const auto image = m_device->acquireNextImage(m_swapchain);
        if (!image && image.error() == rhi::DeviceError::Outdated) {
            m_outdated = true;
            return false;
        }
        const auto target = require(image, "Swapchain acquisition failed");
        if (screenshot) {
            // Submit separately so the swapchain pass can safely reuse the scene's depth target.
            auto *commands = require(m_device->beginCommandList(rhi::QueueType::Graphics), "Cannot start screenshot");
            if (!capture.record(*commands, m_info, [&](rhi::TextureHandle texture) {
                    record(*commands, texture, m_info.width, m_info.height, false);
                })) {
                throw std::runtime_error("Cannot allocate sample screenshot");
            }
            const std::array lists{commands};
            require(m_device->submit(rhi::QueueType::Graphics, lists, {}), "Cannot submit sample screenshot");
        }
        auto *commands = require(m_device->beginCommandList(rhi::QueueType::Graphics), "Cannot start command list");
        record(*commands, target, m_info.width, m_info.height, true);
        const std::array lists{commands};
        require(m_device->submit(rhi::QueueType::Graphics, lists, {}), "Cannot submit sample frame");
        const auto presented = m_device->present(m_swapchain);
        if (!presented && presented.error() == rhi::DeviceError::Outdated) {
            m_outdated = true;
            return false;
        }
        require(presented, "Cannot present sample frame");
        if (screenshot && !capture.save(*screenshot)) {
            throw std::runtime_error("Cannot save sample screenshot: " + screenshot->string());
        }
        return true;
    }

  private:
    std::unique_ptr<Window> m_window;
    std::unique_ptr<rhi::Device> m_device;
    rhi::SwapchainHandle m_swapchain;
    rhi::SwapchainInfo m_info;
    bool m_outdated = false;
};

} // namespace star::sample
