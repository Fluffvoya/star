#include "gpu_culling.hpp"

#include "core/core.hpp"
#include "platform/platform.hpp"
#include "rhi/d3d12.hpp"
#include "rhi/metal.hpp"
#include "rhi/rhi.hpp"
#include "rhi/vulkan.hpp"

#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

const star::LogCategory k_log_category("PresentTriangle", star::LogLevel::Info);

enum class Backend { Vulkan, D3D12, Metal };

[[nodiscard]] std::string_view backendName(Backend backend) {
    switch (backend) {
    case Backend::Vulkan:
        return "Vulkan";
    case Backend::D3D12:
        return "D3D12";
    case Backend::Metal:
        return "Metal";
    }
    return {};
}

[[nodiscard]] std::string_view shaderExtension(Backend backend) {
    switch (backend) {
    case Backend::Vulkan:
        return ".spv";
    case Backend::D3D12:
        return ".dxil";
    case Backend::Metal:
        return ".metal";
    }
    return {};
}

[[nodiscard]] bool has_flag(int argc, char **argv, std::string_view flag) {
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == flag) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::uint64_t parse_frame_limit(int argc, char **argv) {
    constexpr std::string_view prefix = "--frames=";
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (!argument.starts_with(prefix)) {
            continue;
        }
        std::uint64_t frames = 0;
        const std::string_view value = argument.substr(prefix.size());
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), frames);
        if (parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size()) {
            return frames;
        }
    }
    return 0;
}

[[nodiscard]] std::vector<char> loadShaderBytes(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

[[nodiscard]] std::vector<std::uint32_t> spirvWords(std::span<const char> bytes) {
    if (bytes.empty() || bytes.size() % sizeof(std::uint32_t) != 0) {
        return {};
    }
    std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), bytes.data(), bytes.size());
    return words;
}

[[nodiscard]] std::expected<star::rhi::ShaderModuleHandle, star::rhi::DeviceError>
createShader(star::rhi::Device &device, const std::filesystem::path &directory, star::rhi::ShaderStage stage,
             Backend backend, std::string_view name) {
    const auto extension = shaderExtension(backend);
    const auto stem = stage == star::rhi::ShaderStage::Vertex ? "triangle-vertex" : "triangle-fragment";
    const auto path = directory / (std::string(stem) + std::string(extension));
    const auto bytes = loadShaderBytes(path);
    if (bytes.empty()) {
        return std::unexpected(star::rhi::DeviceError::InvalidDescriptor);
    }
    const auto words = backend == Backend::Vulkan ? spirvWords(bytes) : std::vector<std::uint32_t>{};
    return device.createShaderModule({
        .stage = stage,
        .spirv = words,
        .debugName = name,
        .dxil = backend == Backend::D3D12 ? std::as_bytes(std::span(bytes)) : std::span<const std::byte>{},
        .msl = backend == Backend::Metal ? std::string_view(bytes.data(), bytes.size()) : std::string_view{},
        .entry_point = stage == star::rhi::ShaderStage::Vertex ? "vertexMain" : "fragmentMain",
    });
}

[[nodiscard]] std::expected<std::unique_ptr<star::rhi::Device>, star::rhi::DeviceError>
createDevice(Backend backend, const star::rhi::DeviceCreateInfo &info, bool gpu_validation) {
    switch (backend) {
    case Backend::Vulkan:
        return star::rhi::createVulkanDevice(info);
    case Backend::D3D12:
        return star::rhi::createD3D12Device(info, gpu_validation);
    case Backend::Metal:
        return star::rhi::createMetalDevice(info);
    }
    return std::unexpected(star::rhi::DeviceError::InvalidDescriptor);
}

struct Presentation {
    std::unique_ptr<star::Window> window;
    std::unique_ptr<star::rhi::Device> device;
};

[[nodiscard]] std::expected<Presentation, star::rhi::DeviceError> openPresentation(Backend backend, bool validation,
                                                                                   bool gpu_validation, bool modern) {
    auto window = star::createWindow(star::WindowDescriptor{
        .title = "Star Present Triangle",
        .width = 1280,
        .height = 720,
        .vulkan = backend == Backend::Vulkan,
    });
    if (!window) {
        star::log::warning(k_log_category, "{} window unavailable ({})", backendName(backend), window.error().message);
        return std::unexpected(star::rhi::DeviceError::BackendUnavailable);
    }
    const star::rhi::DeviceCreateInfo info{
        .enableValidation = validation,
        .native_window = (*window)->getNativeHandle(),
    };
    auto device = createDevice(backend, info, gpu_validation);
    if (!device) {
        return std::unexpected(device.error());
    }
    const auto &capabilities = (*device)->getCapabilities();
    if (modern && (!capabilities.supportsBindlessBuffers || !capabilities.supportsIndirectDraw)) {
        return std::unexpected(star::rhi::DeviceError::Unsupported);
    }
    return Presentation{std::move(*window), std::move(*device)};
}

} // namespace

int main(int argc, char **argv) {
    const std::uint64_t frame_limit = parse_frame_limit(argc, argv);
    const std::filesystem::path executable_dir = std::filesystem::path(argv[0]).parent_path();
    const bool gpu_validation = has_flag(argc, argv, "--gpu-validation");
    const bool modern = has_flag(argc, argv, "--modern");
#if defined(__APPLE__)
    constexpr Backend default_backend = Backend::Metal;
#elif defined(_WIN32)
    constexpr Backend default_backend = Backend::D3D12;
#else
    constexpr Backend default_backend = Backend::Vulkan;
#endif
    std::optional<Backend> requested;
    for (const auto &option : {std::pair{"--d3d12", Backend::D3D12}, std::pair{"--vulkan", Backend::Vulkan},
                               std::pair{"--metal", Backend::Metal}}) {
        if (!has_flag(argc, argv, option.first)) {
            continue;
        }
        if (requested) {
            star::log::error(k_log_category, "Choose one backend flag");
            return 2;
        }
        requested = option.second;
    }
    if (gpu_validation) {
        if (requested && *requested != Backend::D3D12) {
            star::log::error(k_log_category, "--gpu-validation requires D3D12");
            return 2;
        }
        requested = Backend::D3D12;
    }
    auto backend = requested.value_or(default_backend);

    auto platform = star::PlatformContext::initialize();
    if (!platform) {
        star::log::warning(k_log_category, "Platform unavailable: {}", platform.error().message);
        return 77;
    }
    const bool validation = has_flag(argc, argv, "--validation");
    auto presentation = openPresentation(backend, validation, gpu_validation, modern);
    if (!presentation && !requested && backend == Backend::D3D12 &&
        presentation.error() != star::rhi::DeviceError::OutOfMemory) {
        star::log::warning(k_log_category, "D3D12 unavailable ({}), trying Vulkan",
                           static_cast<int>(presentation.error()));
        backend = Backend::Vulkan;
        presentation = openPresentation(backend, validation, false, modern);
    }
    const auto backend_name = backendName(backend);
    if (!presentation) {
        star::log::warning(k_log_category, "{} device unavailable ({})", backend_name,
                           static_cast<int>(presentation.error()));
        return presentation.error() == star::rhi::DeviceError::BackendUnavailable ? 77 : 1;
    }
    auto &[window, device] = *presentation;
    star::log::info(k_log_category, "{} presentation on {}", backend_name, device->getDeviceName());

    const auto [pixel_width, pixel_height] = window->getPixelSize();
    auto swapchain_result =
        device->createSwapchain(star::rhi::SwapchainDesc{.width = static_cast<std::uint32_t>(pixel_width),
                                                         .height = static_cast<std::uint32_t>(pixel_height),
                                                         .vsync = true,
                                                         .debugName = "Present Triangle Swapchain"});
    if (!swapchain_result) {
        star::log::error(k_log_category, "Swapchain creation failed ({})", static_cast<int>(swapchain_result.error()));
        return 1;
    }
    const star::rhi::SwapchainHandle swapchain = *swapchain_result;
    auto swapchain_info = device->getSwapchainInfo(swapchain);
    if (!swapchain_info) {
        star::log::error(k_log_category, "Swapchain info unavailable");
        return 1;
    }

    const auto vertex_shader =
        createShader(*device, executable_dir, star::rhi::ShaderStage::Vertex, backend, "Triangle Vertex");
    const auto fragment_shader =
        createShader(*device, executable_dir, star::rhi::ShaderStage::Fragment, backend, "Triangle Fragment");
    if (!vertex_shader || !fragment_shader) {
        star::log::error(k_log_category, "{} shader module creation failed", backend_name);
        return 1;
    }
    auto layout_result = device->createPipelineLayout(star::rhi::PipelineLayoutDesc{
        .bind_groups = {},
        .push_constant_size = 0,
        .debugName = "Triangle Layout",
    });
    if (!layout_result) {
        star::log::error(k_log_category, "Pipeline layout creation failed");
        return 1;
    }
    const std::array<star::rhi::TextureFormat, 1> color_formats{swapchain_info->format};
    auto pipeline_result = device->createGraphicsPipeline(star::rhi::GraphicsPipelineDesc{
        .layout = *layout_result,
        .vertex_shader = *vertex_shader,
        .fragment_shader = *fragment_shader,
        .vertex_buffers = {},
        .color_formats = color_formats,
        .debugName = "Triangle Pipeline",
    });
    if (!pipeline_result) {
        star::log::error(k_log_category, "Graphics pipeline creation failed ({})",
                         static_cast<int>(pipeline_result.error()));
        return 1;
    }

    std::optional<star::sample::GpuCullingPass> culling;
    if (modern) {
        const auto bytecode =
            loadShaderBytes(executable_dir / (std::string("triangle-cull") + std::string(shaderExtension(backend))));
        const auto words = backend == Backend::Vulkan ? spirvWords(bytecode) : std::vector<std::uint32_t>{};
        const auto pass = star::sample::GpuCullingPass::create(
            *device,
            {
                .stage = star::rhi::ShaderStage::Compute,
                .spirv = words,
                .debugName = "Cull compute shader",
                .dxil = backend == Backend::D3D12 ? std::as_bytes(std::span(bytecode)) : std::span<const std::byte>{},
                .msl =
                    backend == Backend::Metal ? std::string_view(bytecode.data(), bytecode.size()) : std::string_view{},
                .entry_point = "cullMain",
            });
        if (!pass) {
            star::log::error(k_log_category, "Initialize GPU culling failed ({})", static_cast<int>(pass.error()));
            return 1;
        }
        culling = *pass;
    }

    const auto recreate_swapchain = [&]() {
        const auto [width, height] = window->getPixelSize();
        if (width <= 0 || height <= 0) {
            return true;
        }
        const auto resized =
            device->resizeSwapchain(swapchain, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
        if (!resized) {
            star::log::error(k_log_category, "Swapchain resize failed ({})", static_cast<int>(resized.error()));
        }
        return static_cast<bool>(resized);
    };

    std::uint64_t rendered = 0;
    bool running = true;
    while (running && (frame_limit == 0 || rendered < frame_limit)) {
        const std::span<const star::WindowEvent> events = window->pollEvents();
        (void)events;
        if (window->shouldClose()) {
            break;
        }

        device->beginFrame();
        auto image_result = device->acquireNextImage(swapchain);
        if (!image_result) {
            if (image_result.error() == star::rhi::DeviceError::Outdated) {
                if (!recreate_swapchain()) {
                    running = false;
                    break;
                }
                device->endFrame();
                continue;
            }
            star::log::error(k_log_category, "Image acquire failed ({})", static_cast<int>(image_result.error()));
            running = false;
            device->endFrame();
            break;
        }

        auto commands_result = device->beginCommandList(star::rhi::QueueType::Graphics);
        if (!commands_result) {
            star::log::error(k_log_category, "Command list creation failed");
            running = false;
            device->endFrame();
            break;
        }
        star::rhi::CommandList *commands = *commands_result;
        commands->beginDebugMarker("Present Triangle");
        if (culling) {
            const auto culled = culling->cull(*commands);
            if (!culled) {
                star::log::error(k_log_category, "Record GPU culling failed ({})", static_cast<int>(culled.error()));
                return 1;
            }
        }
        commands->beginRenderPass(star::rhi::RenderPassBeginInfo{
            .color_target = *image_result,
            .present_after = true,
            .clear_color = {0.05F, 0.06F, 0.08F, 1.0F},
            .clear = true,
            .debugName = "Triangle Pass",
        });
        commands->bindGraphicsPipeline(*pipeline_result, {});
        if (culling) {
            const auto indirect = culling->draw(*commands);
            if (!indirect) {
                star::log::error(k_log_category, "Record indirect draws failed ({})",
                                 static_cast<int>(indirect.error()));
                return 1;
            }
        } else {
            commands->draw(3);
        }
        commands->endRenderPass();
        if (culling) {
            culling->copyArguments(*commands);
        }
        commands->endDebugMarker();

        const std::array<star::rhi::CommandList *, 1> lists{commands};
        auto submitted = device->submit(star::rhi::QueueType::Graphics, lists, {});
        if (!submitted) {
            star::log::error(k_log_category, "Submit failed ({})", static_cast<int>(submitted.error()));
            running = false;
            device->endFrame();
            break;
        }
        if (culling) {
            const auto visible = culling->verify(*device);
            if (!visible) {
                star::log::error(k_log_category, "GPU culling readback failed ({})", static_cast<int>(visible.error()));
                return 1;
            }
            if (rendered == 0) {
                star::log::info(k_log_category, "Verified {} visible GPU-generated indirect draws", *visible);
            }
        }
        auto presented = device->present(swapchain);
        if (!presented && presented.error() == star::rhi::DeviceError::Outdated) {
            running = recreate_swapchain();
        } else if (!presented) {
            star::log::error(k_log_category, "Present failed ({})", static_cast<int>(presented.error()));
            running = false;
        } else {
            ++rendered;
        }
        device->endFrame();
    }

    if (const auto idle = device->waitIdle(); !idle) {
        star::log::warning(k_log_category, "Device wait failed before shutdown");
    }
    if (culling) {
        culling->destroy(*device);
    }
    static_cast<void>(device->destroy(*pipeline_result));
    static_cast<void>(device->destroy(*layout_result));
    static_cast<void>(device->destroy(*vertex_shader));
    static_cast<void>(device->destroy(*fragment_shader));
    static_cast<void>(device->destroy(swapchain));
    star::log::info(k_log_category, "Rendered {} frames", rendered);
    return running && (frame_limit == 0 || rendered == frame_limit) ? 0 : 1;
}
