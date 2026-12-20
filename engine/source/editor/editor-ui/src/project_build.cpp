#include "project_build.hpp"

#include "core/log.hpp"

#include <SDL3/SDL_filesystem.h>
#include <imgui.h>

#include <array>
#include <chrono>
#include <fstream>
#include <thread>
#include <utility>
#include <vector>

namespace star::editor {
namespace {

const LogCategory k_log_category("CMake", LogLevel::Info);

} // namespace

ProjectBuild::~ProjectBuild() {
    while (isRunning() && !poll()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

std::expected<void, std::string> ProjectBuild::startNative(const NativeRequest &request) {
    if (isRunning()) {
        return std::unexpected("A build is already in progress");
    }
    const auto *base = SDL_GetBasePath();
    if (!base) {
        return std::unexpected(SDL_GetError());
    }
    std::string tool(base);
#if defined(_WIN32)
    tool += "star.exe";
#else
    tool += "star";
#endif
    std::error_code error;
    const auto project = std::filesystem::absolute(request.project, error).lexically_normal();
    if (error) {
        return std::unexpected(error.message());
    }
    const auto path = project.u8string();
    const auto action = request.command == NativeCommand::Create  ? "new"
                        : request.command == NativeCommand::Build ? "build"
                                                                  : "add";
    const char *option = nullptr;
    switch (request.command) {
    case NativeCommand::Create:
        option = "--template";
        break;
    case NativeCommand::AddObject:
        option = "--object";
        break;
    case NativeCommand::AddComponent:
        option = "--component";
        break;
    case NativeCommand::Build:
        break;
    }
    const char *args[]{tool.c_str(),          action, "--project", reinterpret_cast<const char *>(path.c_str()), option,
                       request.value.c_str(), nullptr};
    const auto root = project.parent_path();
    const auto started = startProcess(args, root, root / "Build/native");
    if (started) {
        log::info(k_log_category, "star {} --project {}", action, args[3]);
    }
    return started;
}

std::expected<void, std::string> ProjectBuild::start(const std::filesystem::path &directory,
                                                     std::string_view configuration,
                                                     const std::filesystem::path &project_root) {
    if (isRunning()) {
        return std::unexpected("A build is already in progress");
    }

    std::ifstream cache(directory / "CMakeCache.txt");
    std::string line;
    bool ninja = false;
    while (std::getline(cache, line)) {
        if (line.ends_with('\r')) {
            line.pop_back();
        }
        if (line == "CMAKE_GENERATOR:INTERNAL=Ninja" || line == "CMAKE_GENERATOR:INTERNAL=Ninja Multi-Config") {
            ninja = true;
            break;
        }
    }
    if (!ninja) {
        return std::unexpected("Choose a directory configured with CMake and Ninja");
    }

    const auto build_path = directory.u8string();
    const std::string config(configuration);
    const char *args[] = {"cmake",
                          "--build",
                          reinterpret_cast<const char *>(build_path.c_str()),
                          configuration.empty() ? nullptr : "--config",
                          config.c_str(),
                          nullptr};
    const auto started = startProcess(args, project_root, directory);
    if (started) {
        log::info(k_log_category, "Building {}", reinterpret_cast<const char *>(build_path.c_str()));
    }
    return started;
}

std::expected<void, std::string> ProjectBuild::startPackage(const std::filesystem::path &project,
                                                            const std::filesystem::path &directory,
                                                            const std::filesystem::path &output,
                                                            const std::string &runtime_dirs,
                                                            const std::string &license_files) {
    if (isRunning()) {
        return std::unexpected("A build is already in progress");
    }
    const char *base = SDL_GetBasePath();
    if (!base) {
        return std::unexpected(SDL_GetError());
    }
    const auto folder = std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t *>(base)));
#if defined(_WIN32)
    const auto tool = (folder / "star.exe").u8string();
    constexpr auto platform = "windows";
#elif defined(__APPLE__)
    const auto tool = (folder / "star").u8string();
    constexpr auto platform = "macos";
#else
    const auto tool = (folder / "star").u8string();
    constexpr auto platform = "linux";
#endif
    const auto project_path = project.u8string();
    const auto build_path = directory.u8string();
    const auto output_path = output.u8string();
    std::vector<const char *> args{reinterpret_cast<const char *>(tool.c_str()),
                                   "package",
                                   "--project",
                                   reinterpret_cast<const char *>(project_path.c_str()),
                                   "--platform",
                                   platform,
                                   "--config",
                                   "shipping",
                                   "--output",
                                   reinterpret_cast<const char *>(output_path.c_str()),
                                   "--build-dir",
                                   reinterpret_cast<const char *>(build_path.c_str())};
    if (!runtime_dirs.empty()) {
        args.insert(args.end(), {"--runtime-dirs", runtime_dirs.c_str()});
    }
    if (!license_files.empty()) {
        args.insert(args.end(), {"--license-files", license_files.c_str()});
    }
    args.push_back(nullptr);
    const auto started = startProcess(args.data(), project.parent_path(), directory);
    if (started) {
        log::info(k_log_category, "Packaging {}", reinterpret_cast<const char *>(project_path.c_str()));
    }
    return started;
}

std::expected<void, std::string> ProjectBuild::startProcess(const char **args,
                                                            const std::filesystem::path &project_root,
                                                            const std::filesystem::path &directory) {
    const auto properties = SDL_CreateProperties();
    if (!properties) {
        return std::unexpected(SDL_GetError());
    }
    const bool ready =
        SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args) &&
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL) &&
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    if (ready) {
        m_process.reset(SDL_CreateProcessWithProperties(properties));
    }
    const std::string error = m_process ? "" : SDL_GetError();
    SDL_DestroyProperties(properties);
    if (!m_process) {
        return std::unexpected(error);
    }

    m_pending_line.clear();
    clearDiagnostics();
    std::error_code path_error;
    m_root = std::filesystem::absolute(project_root.empty() ? "." : project_root, path_error);
    m_build_directory = std::filesystem::absolute(directory, path_error);
    return {};
}

void ProjectBuild::clearDiagnostics() {
    m_diagnostic_order.clear();
    m_diagnostics.clear();
    m_preview.reset();
    m_focus_preview = false;
}

void ProjectBuild::reportLine(std::string_view message) {
    auto level = LogLevel::Info;
    if (auto diagnostic = parseBuildDiagnostic(message)) {
        level = diagnostic->warning ? LogLevel::Warning : LogLevel::Error;
        // Bound retained messages to the size of the console, even for verbose failed builds.
        if (!m_diagnostics.contains(message)) {
            if (auto file = resolveDiagnosticFile(m_root, m_build_directory, diagnostic->file)) {
                diagnostic->file = std::move(*file);
                m_diagnostic_order.push_back(m_diagnostics.emplace(message, std::move(*diagnostic)).first);
                if (m_diagnostic_order.size() > 4096) {
                    m_diagnostics.erase(m_diagnostic_order.front());
                    m_diagnostic_order.pop_front();
                }
            }
        }
    }
    log::write(k_log_category, level, message);
}

void ProjectBuild::drawSourceLink(std::string_view message) {
    const auto found = m_diagnostics.find(message);
    if (found == m_diagnostics.end()) {
        return;
    }
    if (ImGui::SmallButton("Source")) {
        m_preview = readSourcePreview(m_root, found->second);
        m_focus_preview = true;
    }
    ImGui::SetItemTooltip("Show source at line %u", found->second.line);
    ImGui::SameLine();
}

void ProjectBuild::drawSourcePreview() {
    if (!m_preview) {
        return;
    }
    if (m_focus_preview) {
        ImGui::SetNextWindowFocus();
        ImGui::SetNextWindowCollapsed(false);
    }
    ImGui::SetNextWindowSize({800, 420}, ImGuiCond_FirstUseEver);
    bool open = true;
    if (ImGui::Begin("Build Source (read-only)", &open)) {
        if (!*m_preview) {
            ImGui::TextWrapped("%s", m_preview->error().c_str());
        } else {
            const auto &source = **m_preview;
            if (ImGui::SmallButton("Copy location")) {
                ImGui::SetClipboardText(source.location.c_str());
            }
            ImGui::SameLine();
            ImGui::TextWrapped("%s", source.location.c_str());
            ImGui::Separator();
            ImGui::BeginChild("SourceLines", {}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
            if (m_focus_preview) {
                ImGui::SetScrollX(0.0F);
            }
            auto line = source.first_line;
            for (const auto &text : source.lines) {
                const bool highlight = line == source.highlight;
                if (highlight) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0F, 0.77F, 0.30F, 1.0F});
                }
                ImGui::Text("%c %5u", highlight ? '>' : ' ', line);
                ImGui::SameLine(86.0F);
                ImGui::TextUnformatted(text.c_str());
                if (highlight) {
                    if (m_focus_preview) {
                        ImGui::SetScrollHereY(0.5F);
                    }
                    ImGui::PopStyleColor();
                }
                ++line;
            }
            ImGui::EndChild();
        }
        m_focus_preview = false;
    }
    ImGui::End();
    if (!open) {
        m_preview.reset();
    }
}

void ProjectBuild::readOutput() {
    constexpr std::size_t chunk_size = 4096;
    auto *output = SDL_GetProcessOutput(m_process.get());
    if (!output) {
        return;
    }
    std::array<char, chunk_size> buffer{};
    for (int chunk = 0; chunk < 16; ++chunk) {
        const auto bytes = SDL_ReadIO(output, buffer.data(), buffer.size());
        if (bytes == 0) {
            break;
        }
        m_pending_line.append(buffer.data(), bytes);
        std::size_t consumed = 0;
        for (auto end = m_pending_line.find_first_of("\r\n"); end != std::string::npos;
             end = m_pending_line.find_first_of("\r\n", consumed)) {
            if (end > consumed) {
                reportLine(std::string_view(m_pending_line).substr(consumed, end - consumed));
            }
            consumed = end + 1;
        }
        m_pending_line.erase(0, consumed);
        if (m_pending_line.size() >= chunk_size) {
            reportLine(m_pending_line);
            m_pending_line.clear();
        }
    }
}

std::optional<int> ProjectBuild::poll() {
    if (!m_process) {
        return std::nullopt;
    }
    readOutput();
    int status = 0;
    if (!SDL_WaitProcess(m_process.get(), false, &status)) {
        return std::nullopt;
    }
    readOutput();
    if (!m_pending_line.empty()) {
        reportLine(m_pending_line);
        m_pending_line.clear();
    }
    m_process.reset();
    return status;
}

} // namespace star::editor
