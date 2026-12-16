#pragma once
#include "platform/window.hpp"
#include "rhi/d3d11.hpp"
#include "rhi/d3d12.hpp"
#include "rhi/vulkan.hpp"
#include <iostream>
#include <optional>

namespace star {
struct WindowRenderer {
    std::unique_ptr<Window> window;
    std::unique_ptr<rhi::Device> device;
    rhi::SwapchainHandle chain;
    rhi::SwapchainInfo info;
};

inline std::optional<WindowRenderer> openRenderer(WindowDescriptor descriptor, bool validation,
                                                  std::string_view request) {
#ifdef _WIN32
    constexpr std::string_view order[]{"--d3d12", "--vulkan", "--d3d11"};
#else
    constexpr std::string_view order[]{"--vulkan"};
#endif
    for (auto backend : order) {
        if (!request.empty() && backend != request)
            continue;
        descriptor.vulkan = backend == "--vulkan";
        auto window = createWindow(descriptor);
        if (!window) {
            std::cerr << backend << " window unavailable: " << window.error().message << '\n';
            continue;
        }
        const rhi::DeviceCreateInfo info{.enableValidation = validation, .native_window = (*window)->getNativeHandle()};
        auto result = descriptor.vulkan      ? rhi::createVulkanDevice(info)
                      : backend == "--d3d12" ? rhi::createD3D12Device(info)
                                             : rhi::createD3D11Device(info);
        if (!result) {
            std::cerr << backend << " device unavailable (" << int(result.error()) << ")\n";
            continue;
        }
        auto &device = **result;
        // Presentation-only devices cannot draw UI, texture atlases or depth targets.
        auto texture = device.createTexture({.width = 1,
                                             .height = 1,
                                             .usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::RenderTarget,
                                             .debugName = "Surface capability probe"});
        if (!texture) {
            std::cerr << backend << " sampled render targets unavailable (" << int(texture.error()) << ")\n";
            continue;
        }
        static_cast<void>(device.destroy(*texture));
        auto [w, h] = (*window)->getPixelSize();
        auto chain = device.createSwapchain({.width = uint32_t(w > 0 ? w : descriptor.width),
                                             .height = uint32_t(h > 0 ? h : descriptor.height),
                                             .vsync = true,
                                             .debugName = "Application swapchain"});
        if (!chain) {
            std::cerr << backend << " swapchain unavailable (" << int(chain.error()) << ")\n";
            continue;
        }
        auto surface = device.getSwapchainInfo(*chain);
        if (!surface) {
            std::cerr << backend << " swapchain info unavailable\n";
            continue;
        }
        std::cout << "RHI=" << backend.substr(2) << " tier=" << (device.getCapabilities().basic ? "Basic" : "Modern")
                  << " adapter=" << device.getDeviceName() << std::endl;
        return WindowRenderer{std::move(*window), std::move(*result), *chain, *surface};
    }
    return std::nullopt;
}
} // namespace star
