#include "project_picker.hpp"

#include "core/log.hpp"
#include "editor-ui/editor_shell.hpp"
#include "editor/file_io.hpp"
#include "serialization/archive.hpp"

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_filesystem.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <memory>
#include <string_view>
#include <system_error>
#include <utility>

namespace star::editor {
namespace {

const LogCategory k_log_category("Projects", LogLevel::Info);
constexpr std::size_t k_max_recent = 8;
constexpr std::array k_templates{"empty", "2d", "3d"};

std::string pathText(const std::filesystem::path &path) {
    const auto bytes = path.u8string();
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
}

std::filesystem::path fromText(std::string_view text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

using FileChoice = std::promise<std::expected<std::string, std::string>>;

// SDL may call from another thread after the shell has closed. Only the promise crosses that boundary.
void SDLCALL receiveChoice(void *data, const char *const *files, int) noexcept {
    std::unique_ptr<FileChoice> choice(static_cast<FileChoice *>(data));
    try {
        if (!files) {
            choice->set_value(std::unexpected(std::string(SDL_GetError())));
        } else {
            choice->set_value(std::string(files[0] ? files[0] : ""));
        }
    } catch (...) {
        // Destroying an unfulfilled promise reports the error on the UI thread.
    }
}

} // namespace

void ProjectPicker::enableHistory(std::filesystem::path file) {
    if (file.empty()) {
        std::unique_ptr<char, decltype(&SDL_free)> folder(SDL_GetPrefPath("Star", "star-editor"), SDL_free);
        if (!folder) {
            log::warning(k_log_category, "Project history unavailable: {}", SDL_GetError());
            return;
        }
        file = fromText(folder.get()) / "recent-projects.yaml";
    }
    m_file = std::move(file);
    m_recent.clear();
    std::error_code error;
    const auto size = std::filesystem::file_size(m_file, error);
    if (error || size > 1024 * 1024) {
        return;
    }
    std::ifstream input(m_file, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(size))) {
        return;
    }
    const auto yaml = serialization::readYamlValue(bytes);
    const auto *paths = yaml ? std::get_if<serialization::ArchiveValue::Sequence>(&yaml->value) : nullptr;
    if (!paths) {
        log::warning(k_log_category, "Ignoring invalid project history");
        return;
    }
    // Never open a project (or even stat a network share) while reading the history.
    for (const auto &entry : *paths) {
        const auto *text = std::get_if<std::string>(&entry.value);
        if (!text || text->contains('\0')) {
            continue;
        }
        try {
            const auto path = fromText(*text).lexically_normal();
            if (path.is_absolute() && path.extension() == ".starproject" &&
                std::ranges::find(m_recent, path) == m_recent.end()) {
                m_recent.push_back(path);
                if (m_recent.size() == k_max_recent) {
                    break;
                }
            }
        } catch (const std::system_error &) {
            // Skip invalid paths without losing the rest of the list.
        }
    }
}

void ProjectPicker::saveHistory() const {
    if (m_file.empty()) {
        return;
    }
    serialization::ArchiveValue::Sequence entries;
    for (const auto &project : m_recent) {
        entries.push_back({pathText(project)});
    }
    const auto yaml = serialization::writeYamlValue({std::move(entries)});
    if (!yaml || !writeEditorFile(m_file, *yaml)) {
        log::warning(k_log_category, "Could not save recent projects");
    }
}

void ProjectPicker::remember(const std::filesystem::path &project) {
    std::error_code error;
    auto path = std::filesystem::absolute(project, error).lexically_normal();
    if (error || path.extension() != ".starproject" || (!m_recent.empty() && path == m_recent.front())) {
        return;
    }
    std::erase(m_recent, path);
    m_recent.insert(m_recent.begin(), std::move(path));
    if (m_recent.size() > k_max_recent) {
        m_recent.pop_back();
    }
    saveHistory();
}

void ProjectPicker::select(std::string path) {
    m_path = std::move(path);
    m_trust_modules = false;
    m_error.clear();
}

void ProjectPicker::request(Mode mode, const std::filesystem::path &project) {
    m_mode = mode;
    m_selection = 0;
    m_name.clear();
    select(pathText(project));
    m_requested = true;
}

const char *ProjectPicker::title() const {
    switch (m_mode) {
    case Mode::Create:
        return "New C++ Project";
    case Mode::AddType:
        return "Add C++ Type";
    case Mode::Open:
        return "Open Project";
    }
    return "";
}

bool ProjectPicker::isOpen() const { return m_requested || ImGui::IsPopupOpen(title()); }

void ProjectPicker::drawRecent() {
    if (m_recent.empty()) {
        return;
    }
    ImGui::SeparatorText("Recent Projects");
    if (ImGui::BeginListBox("##recent", {-1, ImGui::GetTextLineHeightWithSpacing() * 5})) {
        int id = 0;
        for (const auto &project : m_recent) {
            const auto path = pathText(project);
            ImGui::PushID(id++);
            if (ImGui::Selectable(path.c_str(), m_path == path, ImGuiSelectableFlags_NoAutoClosePopups)) {
                select(path);
            }
            ImGui::SetItemTooltip("%s", path.c_str());
            ImGui::PopID();
        }
        ImGui::EndListBox();
    }
    if (ImGui::SmallButton("Clear List")) {
        m_recent.clear();
        saveHistory();
    }
}

void ProjectPicker::drawPath() {
    if (m_dialog.valid() && m_dialog.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            auto choice = m_dialog.get();
            if (!choice) {
                m_error = std::move(choice.error());
            } else if (!choice->empty()) {
                select(std::move(*choice));
            }
        } catch (const std::future_error &) {
            m_error = "Could not read the file selection";
        }
    }
    ImGui::BeginDisabled(m_dialog.valid());
    ImGui::TextUnformatted(m_mode == Mode::Create ? "Parent folder" : "Project file (.starproject)");
    ImGui::SetNextItemWidth(-100);
    if (ImGui::InputText("##project", &m_path)) {
        m_trust_modules = false;
        m_error.clear();
    }
    ImGui::SameLine();
    if (ImGui::Button("Browse...")) {
        static constexpr SDL_DialogFileFilter filter{"Star project", "starproject"};
        auto choice = std::make_unique<FileChoice>();
        m_dialog = choice->get_future();
        if (m_mode == Mode::Create) {
            SDL_ShowOpenFolderDialog(receiveChoice, choice.release(), nullptr, nullptr, false);
        } else {
            SDL_ShowOpenFileDialog(receiveChoice, choice.release(), nullptr, &filter, 1, nullptr, false);
        }
    }
    ImGui::EndDisabled();
}

std::optional<NativeRequest> ProjectPicker::submit(EditorShell &shell) try {
    m_error.clear();
    auto path = std::filesystem::absolute(fromText(m_path)).lexically_normal();
    if (m_mode == Mode::Create) {
        // A name must not redirect creation outside the chosen parent. The CLI validates the remaining rules.
        const auto name = fromText(m_name);
        if (name.has_parent_path() || name == "." || name == "..") {
            m_error = "Enter a project name without a directory";
            return {};
        }
        path /= name;
        path /= name;
        path += ".starproject";
        return NativeRequest{NativeCommand::Create, std::move(path),
                             k_templates[static_cast<std::size_t>(m_selection)]};
    }
    if (m_mode == Mode::AddType) {
        const auto kind = m_selection == 0 ? NativeCommand::AddObject : NativeCommand::AddComponent;
        return NativeRequest{kind, std::move(path), m_name};
    }
    if (auto opened = shell.openProject(path, m_trust_modules); !opened) {
        m_error = std::move(opened.error().message);
    }
    return {};
} catch (const std::system_error &) {
    m_error = "Invalid project path";
    return {};
}

std::optional<NativeRequest> ProjectPicker::draw(EditorShell &shell) {
    if (std::exchange(m_requested, false)) {
        ImGui::OpenPopup(title());
    }
    if (!isOpen()) {
        return {};
    }
    ImGui::SetNextWindowSize({std::min(620.0F, ImGui::GetMainViewport()->WorkSize.x), 0});
    if (!ImGui::BeginPopupModal(title(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return {};
    }
    if (m_mode != Mode::AddType) {
        drawPath();
    }
    ImGui::BeginDisabled(m_dialog.valid());
    const char *action = "Open";
    if (m_mode == Mode::Open) {
        drawRecent();
        ImGui::Separator();
        ImGui::Checkbox("I trust this project and allow its C++ modules to run", &m_trust_modules);
    } else if (m_mode == Mode::Create) {
        action = "Create, Build and Open";
        if (ImGui::InputTextWithHint("Project name", "MyGame", &m_name)) {
            m_error.clear();
        }
        static constexpr const char *templates[]{"Empty", "2D", "3D"};
        ImGui::Combo("Template", &m_selection, templates, IM_ARRAYSIZE(templates));
        ImGui::TextWrapped(
            "Creates a new folder and runs the generated C++ module. See Output Log for build progress.");
        if (!m_name.empty()) {
            ImGui::TextWrapped("%s/%s/%s.starproject", m_path.c_str(), m_name.c_str(), m_name.c_str());
        }
    } else {
        action = "Add, Build and Reload";
        ImGui::TextWrapped("%s", m_path.c_str());
        static constexpr const char *kinds[]{"GameObject", "Component"};
        ImGui::Combo("Kind", &m_selection, kinds, IM_ARRAYSIZE(kinds));
        ImGui::InputTextWithHint("Type name", "UpperCamelCase", &m_name);
    }
    if (!m_error.empty()) {
        ImGui::TextWrapped("%s", m_error.c_str());
    }
    std::optional<NativeRequest> request;
    ImGui::BeginDisabled(m_path.empty() || (m_mode != Mode::Open && m_name.empty()));
    if (ImGui::Button(action)) {
        request = submit(shell);
        if (m_error.empty()) {
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || (!m_dialog.valid() && ImGui::IsKeyPressed(ImGuiKey_Escape))) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::EndPopup();
    return request;
}

} // namespace star::editor
