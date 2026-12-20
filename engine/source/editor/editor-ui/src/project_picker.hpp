#pragma once

#include "project_build.hpp"

#include <expected>
#include <filesystem>
#include <future>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace star::editor {

class EditorShell;

class ProjectPicker final {
  public:
    enum class Mode { Open, Create, AddType };

    void enableHistory(std::filesystem::path file);
    void remember(const std::filesystem::path &project);
    [[nodiscard]] std::span<const std::filesystem::path> recent() const noexcept { return m_recent; }

    void request(Mode mode, const std::filesystem::path &project = {});
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] std::optional<NativeRequest> draw(EditorShell &shell);

  private:
    void saveHistory() const;
    void select(std::string path);
    void drawRecent();
    void drawPath();
    [[nodiscard]] const char *title() const;
    [[nodiscard]] std::optional<NativeRequest> submit(EditorShell &shell);

    std::filesystem::path m_file;
    std::vector<std::filesystem::path> m_recent;
    std::future<std::expected<std::string, std::string>> m_dialog;
    Mode m_mode = Mode::Open;
    std::string m_path;
    std::string m_name;
    int m_selection = 0;
    std::string m_error;
    bool m_trust_modules = false;
    bool m_requested = false;
};

} // namespace star::editor
