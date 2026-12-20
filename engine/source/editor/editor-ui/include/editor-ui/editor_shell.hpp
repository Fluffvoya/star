#pragma once

#include "editor-ui/export.hpp"
#include "editor-ui/imgui_layer.hpp"
#include "editor/document.hpp"
#include "editor/project.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace star::editor {

struct EditorShellStatus {
    float frame_time_ms = 0.0F;
    float fps = 0.0F;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t draw_calls = 0;
    std::string_view device_name;
};

// Borrowed for diagnostics. The viewport owns both targets and can replace them during draw().
struct EditorViewportTargets {
    rhi::TextureHandle color;
    rhi::TextureHandle depth;
};

// Host-rendered controls keep extensions independent of the private ImGui context.
class STAR_EDITORUI_API PanelUi final {
  public:
    void heading(const char *label);
    void text(const std::string &value);
    bool button(const char *label);
    bool checkbox(const char *label, bool &value);
    bool input(const char *label, std::string &value);
};

using PanelDraw = std::function<void(PanelUi &, EditorDocument *, const EditorShellStatus &)>;

// Main frame of the editor: menu bar, docking layout and editor panels.
class STAR_EDITORUI_API EditorShell final {
  public:
    EditorShell();
    ~EditorShell();
    EditorShell(const EditorShell &) = delete;
    EditorShell &operator=(const EditorShell &) = delete;

    // Register on the UI thread outside draw(). Unregister before unloading the owner.
    [[nodiscard]] std::expected<void, UiError> registerPanel(std::string id, PanelDraw draw);
    [[nodiscard]] bool unregisterPanel(std::string_view id);
    [[nodiscard]] std::expected<void, UiError> applyLayout(std::string_view markup);
    void setLayoutFile(std::filesystem::path path);

    void setDocument(std::shared_ptr<EditorDocument> document);
    [[nodiscard]] std::shared_ptr<EditorDocument> getDocument() const;
    // Use the same unsaved-changes prompt as opening a scene from the content browser.
    [[nodiscard]] std::expected<void, UiError> requestOpenScene(const std::filesystem::path &path);
    void setProjectRoot(std::filesystem::path root);
    void setProject(std::shared_ptr<EditorProject> project);
    [[nodiscard]] const std::filesystem::path &getProjectRoot() const noexcept;
    // Open between frames. Trust is local to this call and is never stored in project history.
    [[nodiscard]] std::expected<void, UiError> openProject(const std::filesystem::path &path,
                                                           bool trust_modules = false);
    // An empty path selects the current user's editor preferences. Without this call history stays in memory.
    void enableProjectHistory(std::filesystem::path file = {});
    [[nodiscard]] std::span<const std::filesystem::path> getRecentProjects() const noexcept;
    // The device and layer outlive the shell.
    [[nodiscard]] std::expected<void, UiError> initializeViewport(rhi::Device &device, ImGuiLayer &layer,
                                                                  const std::filesystem::path &shader_directory);

    void draw(const EditorShellStatus &status);
    void renderViewport(rhi::CommandList &commands);
    [[nodiscard]] EditorViewportTargets getViewportTargets() const noexcept;

    [[nodiscard]] bool shouldQuit() const noexcept;
    void requestQuit();

  private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace star::editor
