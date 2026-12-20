#pragma once

#include "build_diagnostic.hpp"

#include <SDL3/SDL_process.h>

#include <deque>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace star::editor {

enum class NativeCommand { Create, Build, AddObject, AddComponent };

struct NativeRequest {
    NativeCommand command;
    std::filesystem::path project;
    std::string value;
};

class ProjectBuild final {
  public:
    ~ProjectBuild();
    [[nodiscard]] std::expected<void, std::string> startNative(const NativeRequest &request);
    [[nodiscard]] std::expected<void, std::string> start(const std::filesystem::path &directory,
                                                         std::string_view configuration,
                                                         const std::filesystem::path &project_root);
    [[nodiscard]] std::expected<void, std::string> startPackage(const std::filesystem::path &project,
                                                                const std::filesystem::path &directory,
                                                                const std::filesystem::path &output,
                                                                const std::string &runtime_dirs,
                                                                const std::string &license_files);
    [[nodiscard]] std::optional<int> poll();
    [[nodiscard]] bool isRunning() const noexcept { return m_process != nullptr; }
    void clearDiagnostics();
    void drawSourceLink(std::string_view message);
    void drawSourcePreview();

  private:
    [[nodiscard]] std::expected<void, std::string>
    startProcess(const char **args, const std::filesystem::path &project_root, const std::filesystem::path &directory);
    void readOutput();
    void reportLine(std::string_view message);

    std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> m_process{nullptr, &SDL_DestroyProcess};
    std::string m_pending_line;
    std::filesystem::path m_root;
    std::filesystem::path m_build_directory;
    std::map<std::string, BuildDiagnostic, std::less<>> m_diagnostics;
    std::deque<decltype(m_diagnostics)::iterator> m_diagnostic_order;
    std::optional<std::expected<SourcePreview, std::string>> m_preview;
    bool m_focus_preview = false;
};

} // namespace star::editor
