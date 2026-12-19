#pragma once

#include "../../common/window_renderer.hpp"
#include "core/log.hpp"
#include "editor-ui/editor_shell.hpp"

#include <SDL3/SDL_video.h>

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <utility>

namespace star::editor::tests {

// Run on the UI thread after present. Leave two frames for the native resize and docking layout to settle.
class LifecycleCheck {
  public:
    static constexpr std::uint64_t frame_count = 12;

    [[nodiscard]] std::expected<void, UiError> afterFrame(const WindowRenderer &surface, EditorShell &shell,
                                                         const ImGuiLayer &layer, std::uint64_t frame, bool presented) {
        if (frame % 3 != 0) {
            return {};
        }
        const auto size = surface.window->getPixelSize();
        const auto &info = surface.info;
        if (!presented || size.first <= 0 || size.second <= 0 || size == m_last_size ||
            info.width != static_cast<std::uint32_t>(size.first) ||
            info.height != static_cast<std::uint32_t>(size.second)) {
            return std::unexpected(UiError{"Swapchain did not present at the new window size"});
        }
        const auto targets = shell.getViewportTargets();
        const auto &device = *surface.device;
        if (!device.isAlive(targets.color) || (targets.depth.isValid() && !device.isAlive(targets.depth))) {
            return std::unexpected(UiError{"Missing live viewport textures"});
        }
        if (m_last_targets.color.isValid() &&
            (device.isAlive(m_last_targets.color) ||
             (m_last_targets.depth.isValid() && device.isAlive(m_last_targets.depth)) ||
             m_last_targets.depth.isValid() != targets.depth.isValid())) {
            return std::unexpected(UiError{"Viewport did not replace its targets and release the previous textures"});
        }
        const auto images = layer.getImageDrawCallCount();
        if (layer.getRegisteredTextureCount() != 1 || images == 0 || layer.getDrawCallCount() <= images) {
            return std::unexpected(UiError{"Expected a single registered viewport and draws with both it and the font atlas"});
        }
        static const LogCategory category("EditorLifecycle", LogLevel::Info);
        log::info(category, "Frame {}: {}x{}, depth={}, image draws={}, atlas draws={}", frame, info.width, info.height,
                  targets.depth.isValid(), images, layer.getDrawCallCount() - images);
        if (frame == frame_count) {
            log::info(category, "Editor lifecycle passed: 3 scene reopens and 3 window resizes");
            return {};
        }
        m_last_size = size;
        m_last_targets = targets;

        const std::weak_ptr<EditorDocument> previous = shell.getDocument();
        if (previous.expired() || shell.getDocument()->getPath().empty()) {
            return std::unexpected(UiError{"Expected a scene loaded from disk"});
        }
        const auto path = shell.getDocument()->getPath();
        if (auto opened = shell.requestOpenScene(path); !opened) {
            return opened;
        }
        if (!previous.expired() || !shell.getDocument() || shell.getDocument()->getPath() != path) {
            return std::unexpected(UiError{"Reopening the scene did not release the previous document"});
        }

        auto *native = static_cast<SDL_Window *>(surface.window->getNativeHandle());
        constexpr std::array sizes{std::pair{1200, 675}, std::pair{1360, 765}, std::pair{1600, 900}};
        const auto [width, height] = sizes[frame / 3 - 1];
        if (!SDL_SetWindowSize(native, width, height) || !SDL_SyncWindow(native)) {
            return std::unexpected(UiError{"Failed to resize the editor window"});
        }
        return {};
    }

  private:
    std::pair<std::int32_t, std::int32_t> m_last_size{};
    EditorViewportTargets m_last_targets{};
};

} // namespace star::editor::tests
