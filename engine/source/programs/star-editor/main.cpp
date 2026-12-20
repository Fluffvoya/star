#include "../common/screenshot.hpp"
#include "../common/window_renderer.hpp"
#include "core/core.hpp"
#include "editor-ui/editor_shell.hpp"
#include "editor-ui/imgui_layer.hpp"
#include "editor/document.hpp"
#include "editor/project.hpp"
#include "platform/platform.hpp"
#include "rhi/rhi.hpp"
#include "scene/world.hpp"

#if defined(STAR_TEST_EDITOR_LIFECYCLE)
#include "tests/lifecycle_check.hpp"
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string_view>
#include <thread>
#include <vector>

namespace {

const star::LogCategory k_log_category("StarEditor", star::LogLevel::Debug);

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

[[nodiscard]] std::filesystem::path parse_path_option(int argc, char **argv, std::string_view prefix) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument.starts_with(prefix)) {
            return std::filesystem::path(argument.substr(prefix.size()));
        }
    }
    return {};
}

[[nodiscard]] bool prepare_saved_directories() {
    std::error_code error;
    std::filesystem::create_directories("Saved/Logs", error);
    if (error) {
        return false;
    }
    return static_cast<bool>(star::log::setFileSink("Saved/Logs/StarEditor.log"));
}

} // namespace

int main(int argc, char **argv) {
    auto frame_limit = parse_frame_limit(argc, argv);
    const bool verify_lifecycle = has_flag(argc, argv, "--verify-lifecycle");
#if defined(STAR_TEST_EDITOR_LIFECYCLE)
    star::editor::tests::LifecycleCheck lifecycle;
    if (verify_lifecycle) {
        if (frame_limit != 0 && frame_limit != lifecycle.frame_count) {
            star::log::error(k_log_category, "--verify-lifecycle requires {} frames", lifecycle.frame_count);
            return 1;
        }
        frame_limit = lifecycle.frame_count;
    }
#else
    if (verify_lifecycle) {
        star::log::error(k_log_category, "--verify-lifecycle requires a Windows test build");
        return 1;
    }
#endif
    const bool validation = has_flag(argc, argv, "--validation");
    if (!prepare_saved_directories()) {
        star::log::warning(k_log_category, "Log directory unavailable; continuing without a file sink");
    }

    auto platform = star::PlatformContext::initialize();
    if (!platform) {
        star::log::error(k_log_category, "Platform initialization failed: {}", platform.error().message);
        return 1;
    }
    std::string_view request;
    for (auto flag : {"--d3d12", "--vulkan", "--d3d11"}) {
        if (has_flag(argc, argv, flag)) {
            if (!request.empty()) {
                star::log::error(k_log_category, "Select only one RHI");
                return 1;
            }
            request = flag;
        }
    }
    auto surface = star::openRenderer({.title = "Star Editor", .width = 1600, .height = 900}, validation, request);
    if (!surface) {
        star::log::error(k_log_category, "No compatible renderer for {}", request);
        return 1;
    }
    auto &window = surface->window;
    auto &device = surface->device;
    auto swapchain = surface->chain;
    auto &swapchain_info = surface->info;
    if (const auto text_input = window->startTextInput(); !text_input) {
        star::log::warning(k_log_category, "Text input unavailable: {}", text_input.error().message);
    }
    star::log::info(k_log_category, "Editing on {}", device->getDeviceName());

    const std::filesystem::path executable_dir = std::filesystem::path(argv[0]).parent_path();
    auto layer_result = star::editor::ImGuiLayer::create(star::editor::ImGuiLayerOptions{
        .device = device.get(),
        .color_format = swapchain_info.format,
        .shader_directory = executable_dir,
        .enable_docking = true,
        .font_size = 16.0F,
        .native_window = window->getNativeHandle(),
        .enable_platform_viewports = !has_flag(argc, argv, "--single-window"),
        .persist_layout = !verify_lifecycle,
    });
    if (!layer_result) {
        star::log::error(k_log_category, "ImGui initialization failed: {}", layer_result.error().message);
        return 1;
    }
    std::vector<std::filesystem::path> game_modules;
    if (auto override = parse_path_option(argc, argv, "--game-module="); !override.empty()) {
        game_modules.push_back(std::move(override));
    }
    auto scene_path = parse_path_option(argc, argv, "--scene=");
    std::filesystem::path project_root = parse_path_option(argc, argv, "--project=");
    if (project_root.empty()) {
        for (int index = 1; index < argc; ++index) {
            const std::string_view argument(argv[index]);
            if (!argument.starts_with("--")) {
                project_root = std::filesystem::path(argument);
                break;
            }
        }
    }
    std::shared_ptr<star::editor::EditorProject> project;
    if (project_root.extension() == ".starproject") {
        const auto opened = star::editor::EditorProject::open(project_root);
        if (!opened) {
            star::log::error(k_log_category, "Project open failed: {}", opened.error().message);
            return 1;
        }
        project = *opened;
        const auto &settings = project->getSettings();
        if (scene_path.empty()) {
            scene_path = project->resolve(settings.startup_scene);
        }
        if (game_modules.empty()) {
            for (const auto &path : settings.modules) {
                game_modules.push_back(project->resolve(path));
            }
        }
    }

    std::unique_ptr<star::editor::ImGuiLayer> layer = std::move(*layer_result);
    star::editor::EditorShell shell;
    if (project) {
        shell.setProject(std::move(project));
    } else {
        shell.setProjectRoot(project_root.empty() ? std::filesystem::path(".") : project_root);
    }
    if (const auto viewport = shell.initializeViewport(*device, *layer, executable_dir); !viewport) {
        star::log::error(k_log_category, "Scene viewport unavailable: {}", viewport.error().message);
        return 1;
    }

    std::shared_ptr<star::editor::EditorDocument> document;
    if (!scene_path.empty()) {
        auto opened = star::editor::EditorDocument::openWithModules(scene_path, game_modules);
        if (!opened) {
            star::log::error(k_log_category, "Open failed: {}", opened.error().message);
            if (verify_lifecycle) {
                return 1;
            }
        } else {
            document = *opened;
        }
    }
    if (!document) {
        auto created = star::editor::EditorDocument::createEmptyWithModules("Untitled", game_modules);
        if (!created) {
            star::log::error(k_log_category, "Scene creation failed: {}", created.error().message);
            return 1;
        }
        document = *created;
    }
    if (const auto objects = document->getScene().getObjects(); !objects.empty()) {
        if (const star::GameObject *first = document->getScene().findObject(objects.front()); first != nullptr) {
            document->select(first->getGuid(), false);
        }
    }
    shell.setDocument(std::move(document));
    if (frame_limit == 0) {
        shell.enableProjectHistory();
    }
    const auto registered =
        shell.registerPanel("Scene Report", [](star::editor::PanelUi &ui, star::editor::EditorDocument *active,
                                               const star::editor::EditorShellStatus &status) {
            if (!active) {
                ui.text("No scene open");
                return;
            }
            ui.heading("Scene summary");
            ui.text(active->getName());
            ui.text(std::format("Objects   {}    /    Selected   {}", active->getScene().getObjectCount(),
                                active->getSelection().size()));
            if (!active->getSelection().empty() && ui.button("Clear selection"))
                active->clearSelection();
            ui.heading("History");
            ui.text(active->canUndo() ? std::format("Undo: {}", active->getUndoName()) : "No changes");
            if (active->canRedo())
                ui.text(std::format("Redo: {}", active->getRedoName()));
            ui.heading("Renderer");
            ui.text(std::string(status.device_name));
            ui.text(std::format("{} x {}   /   {:.1f} ms", status.width, status.height, status.frame_time_ms));
        });
    if (!registered)
        star::log::error(k_log_category, "{}", registered.error().message);
    shell.setLayoutFile(parse_path_option(argc, argv, "--layout="));

    const auto recreate_swapchain = [&](std::uint32_t next_width, std::uint32_t next_height) {
        const auto resized = device->resizeSwapchain(swapchain, next_width, next_height);
        if (!resized) {
            star::log::error(k_log_category, "Swapchain resize failed ({})", static_cast<int>(resized.error()));
            return false;
        }
        const auto info = device->getSwapchainInfo(swapchain);
        if (!info || info->format != swapchain_info.format) {
            star::log::error(k_log_category, "Resized swapchain is incompatible with the editor UI");
            return false;
        }
        swapchain_info = *info;
        return true;
    };

    const std::array<float, 4> clear_color{0.10F, 0.11F, 0.13F, 1.0F};
    const std::filesystem::path screenshot_path = parse_path_option(argc, argv, "--screenshot=");

    bool capture_pending = !screenshot_path.empty();

    auto previous = std::chrono::steady_clock::now();
    std::uint64_t rendered = 0;
    bool running = true;
    while (running && (frame_limit == 0 || rendered < frame_limit)) {
        const auto frame_start = std::chrono::steady_clock::now();
        const float delta_seconds = std::chrono::duration<float>(frame_start - previous).count();
        previous = frame_start;

        const auto forward_event = [](const void *event, void *context) {
            static_cast<star::editor::ImGuiLayer *>(context)->processNativeEvent(event);
        };
        for (const star::WindowEvent &event : window->pollEvents(forward_event, layer.get())) {
            layer->processEvent(event);
            if (event.type == star::WindowEventType::CloseRequested) {
                shell.requestQuit();
            }
        }
        if (shell.shouldQuit()) {
            break;
        }

        const auto [native_width, native_height] = window->getPixelSize();
        const auto drawable_width = static_cast<std::uint32_t>(std::max(native_width, 0));
        const auto drawable_height = static_cast<std::uint32_t>(std::max(native_height, 0));
        const bool draw_main = drawable_width > 0 && drawable_height > 0;
        // A compositor can keep presenting the old images scaled to the new window without reporting Outdated.
        if (draw_main && (drawable_width != swapchain_info.width || drawable_height != swapchain_info.height) &&
            !recreate_swapchain(drawable_width, drawable_height)) {
            running = false;
            break;
        }
        if (!draw_main) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            if (!layer->usesPlatformViewports()) {
                previous = std::chrono::steady_clock::now();
                continue;
            }
        }

        device->beginFrame();
        star::rhi::TextureHandle image;
        if (draw_main) {
            const auto acquired = device->acquireNextImage(swapchain);
            if (acquired) {
                image = *acquired;
            } else if (acquired.error() != star::rhi::DeviceError::Outdated ||
                       !recreate_swapchain(drawable_width, drawable_height)) {
                star::log::error(k_log_category, "Image acquire failed ({})", static_cast<int>(acquired.error()));
                running = false;
                device->endFrame();
                break;
            }
        }

        layer->beginFrame(drawable_width, drawable_height, delta_seconds);
        const float frame_ms = delta_seconds * 1000.0F;
        star::editor::EditorShellStatus status{};
        status.frame_time_ms = frame_ms;
        status.fps = frame_ms > 0.0F ? 1000.0F / frame_ms : 0.0F;
        status.width = drawable_width;
        status.height = drawable_height;
        status.draw_calls = layer->getDrawCallCount();
        status.device_name = device->getDeviceName();
        shell.draw(status);
        layer->endFrame();

        auto commands_result = device->beginCommandList(star::rhi::QueueType::Graphics);
        if (!commands_result) {
            star::log::error(k_log_category, "Command list creation failed");
            running = false;
            device->endFrame();
            break;
        }
        star::rhi::CommandList *commands = *commands_result;
        commands->beginDebugMarker("Editor Frame");
        shell.renderViewport(*commands);

        star::Screenshot capture(*device);
        const bool capture_now = image.isValid() && capture_pending && (verify_lifecycle ? rendered + 1 == frame_limit
                                                                                        : rendered >= 2);
        if (capture_now) {
            const bool recorded = capture.record(*commands, swapchain_info, [&](star::rhi::TextureHandle target) {
                layer->render(*commands, target, false, clear_color);
            });
            if (!recorded) {
                star::log::error(k_log_category, "Cannot allocate screenshot resources");
                running = false;
            }
        }

        if (image.isValid()) {
            layer->render(*commands, image, true, clear_color);
        }
        commands->endDebugMarker();

        const std::array lists{commands};
        if (!device->submit(star::rhi::QueueType::Graphics, lists, {})) {
            star::log::error(k_log_category, "Frame submission failed");
            running = false;
            device->endFrame();
            break;
        }
        bool frame_presented = false;
        if (image.isValid()) {
            const auto presented = device->present(swapchain);
            frame_presented = presented.has_value();
            if (!frame_presented && (presented.error() != star::rhi::DeviceError::Outdated ||
                                     !recreate_swapchain(drawable_width, drawable_height))) {
                star::log::error(k_log_category, "Present failed ({})", static_cast<int>(presented.error()));
                running = false;
            }
        }
        layer->renderPlatformWindows();
        device->endFrame();
        ++rendered;

        if (running && capture_now) {
            if (!capture.save(screenshot_path)) {
                star::log::error(k_log_category, "Screenshot failed: {}", screenshot_path.string());
                running = false;
                break;
            }
            star::log::info(k_log_category, "Screenshot written: {}", screenshot_path.string());
            capture_pending = false;
        }
#if defined(STAR_TEST_EDITOR_LIFECYCLE)
        if (running && verify_lifecycle) {
            if (auto check = lifecycle.afterFrame(*surface, shell, *layer, rendered, frame_presented); !check) {
                star::log::error(k_log_category, "Editor lifecycle failed: {}", check.error().message);
                running = false;
            }
        }
#endif
    }

    star::log::info(k_log_category, "Last frame recorded {} ImGui draw calls", layer->getDrawCallCount());
    static_cast<void>(device->waitIdle());
    static_cast<void>(device->destroy(swapchain));
    star::log::info(k_log_category, "Editor stopped after {} frames", rendered);
    return running && (!verify_lifecycle || rendered == frame_limit) ? 0 : 1;
}
