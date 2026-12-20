#include "editor-ui/editor_shell.hpp"

#include "core/log.hpp"
#include "editor/command.hpp"
#if defined(STAR_WITH_PROJECT_COOK)
#include "asset-pipeline/asset_database.hpp"
#include "editor/prefab.hpp"
#include "editor/project_cook.hpp"
#include "editor/texture_preview.hpp"
#endif
#include "project_build.hpp"
#include "project_picker.hpp"
#include "scene/scene_archive.hpp"
#include "scene/world.hpp"
#include "scene_viewport.hpp"
#include "sprite_atlas_editor.hpp"
#include "tilemap_editor.hpp"
#include "workspace.hpp"
#include <fstream>

#if defined(STAR_EDITOR_MODEL_IMPORT)
#include "asset-pipeline/convex_decomposition.hpp"

#include <chrono>
#include <exception>
#endif

#include <ImGuizmo.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace star::editor {
namespace {

const LogCategory k_log_category("EditorShell", LogLevel::Info);

bool matchesSearch(const std::string &text, const std::string &query) {
    return query.empty() || ImStristr(text.c_str(), nullptr, query.c_str(), nullptr);
}

struct ConsoleEntry {
    LogLevel level = LogLevel::Info;
    std::string category;
    std::string message;
};

[[nodiscard]] std::string componentLabel(const reflect::TypeInfo &type) {
    constexpr std::string_view prefix = "star::";
    return std::string(type.name.starts_with(prefix) ? type.name.substr(prefix.size()) : type.name);
}

void drawPropertyLabel(const std::string &name) {
    const float start = ImGui::GetCursorPosX();
    const float label_width = ImGui::GetContentRegionAvail().x * 0.40F;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name.c_str());
    if (ImGui::CalcTextSize(name.c_str()).x + ImGui::GetStyle().ItemSpacing.x <= label_width) {
        ImGui::SameLine(start + label_width);
    }
}

[[nodiscard]] ImVec4 level_color(LogLevel level) {
    switch (level) {
    case LogLevel::Trace:
        return ImVec4(0.55F, 0.55F, 0.55F, 1.0F);
    case LogLevel::Debug:
        return ImVec4(0.70F, 0.70F, 0.70F, 1.0F);
    case LogLevel::Info:
        return ImVec4(0.85F, 0.85F, 0.85F, 1.0F);
    case LogLevel::Warning:
        return ImVec4(0.95F, 0.75F, 0.25F, 1.0F);
    case LogLevel::Error:
        return ImVec4(0.95F, 0.35F, 0.35F, 1.0F);
    case LogLevel::Fatal:
        return ImVec4(1.00F, 0.20F, 0.20F, 1.0F);
    }
    return ImVec4(1.0F, 1.0F, 1.0F, 1.0F);
}

} // namespace

struct EditorShell::Impl {
    bool quit = false;
    bool quit_requested = false;
    bool confirm_transition = false;
    std::shared_ptr<EditorDocument> next_document;
    std::string save_error;
    bool layout_initialized = false;
    struct Extension {
        PanelDraw draw;
        bool visible = false;
    };
    std::map<std::string, Extension> extensions;
    bool drawing = false;
    std::optional<DockLayout> pending_layout;
    std::filesystem::path layout_file;
    std::string layout_error;
    std::string hierarchy_search, content_search, log_search;
    int asset_type = 0;
    bool grid = true;
    bool show_console = true;
    bool show_stats = true;
    bool show_hierarchy = true;
    bool show_inspector = true;
    bool show_content = true;
    bool show_viewport = true;
    bool show_demo = false;
    bool auto_scroll = true;
    LogLevel minimum_level = LogLevel::Info;
    log::LogSinkId sink = 0;
    std::mutex mutex;
    std::deque<ConsoleEntry> entries;

    std::shared_ptr<EditorDocument> document;
    std::shared_ptr<EditorDocument> play_document;
    bool play_paused = false;
    bool simulate = false;
    bool step_requested = false;
    std::string reload_status;
    ProjectBuild project_build;
    ProjectPicker project_picker;
    std::optional<NativeRequest> native_request;
    bool quit_after_build = false;
#if defined(STAR_EDITOR_PACKAGE)
    bool show_package = false;
    bool package_running = false;
    std::string package_build_directory;
    std::string package_output = "Build/Release";
    std::string package_runtime_dirs;
    std::string package_license_files;
    std::string package_status;
#endif
    std::unique_ptr<SceneViewport> scene_viewport;
    std::filesystem::path project_root;
    std::shared_ptr<EditorProject> project;
    std::optional<ProjectSettings> project_draft;
    bool show_project_settings = false;
    std::string project_save_error;
    std::vector<std::filesystem::path> scenes;
#if defined(STAR_WITH_PROJECT_COOK)
    asset_pipeline::AssetDatabase assets;
    std::optional<PrefabSource> prefab;
    std::string prefab_name = "NewPrefab";
    Guid selected_asset;
    std::string move_destination;
    std::string asset_report;
    std::optional<PrefabSource> preview;
#endif
    std::vector<std::filesystem::path> tilemaps;
    std::vector<std::filesystem::path> tilesets;
    std::vector<std::filesystem::path> atlases;
    TilemapEditor tilemap_editor;
    SpriteAtlasEditorPanel atlas_editor;
    double next_scan = 0.0;
    char rename_buffer[128] = {};
    Guid rename_target;
#if defined(STAR_EDITOR_MODEL_IMPORT)
    Guid convex_bake_asset;
    std::string convex_bake_name;
    std::string convex_bake_status;
    asset_pipeline::ConvexDecompositionSettings convex_bake_settings;
    std::future<std::string> convex_bake_task;
#endif

    static void on_log(const log::LogRecord &record, void *user_data) {
        auto *self = static_cast<Impl *>(user_data);
        if (self == nullptr) {
            return;
        }
        std::scoped_lock lock(self->mutex);
        try {
            self->entries.push_back(
                ConsoleEntry{record.level, std::string(record.category), std::string(record.message)});
        } catch (...) {
            return;
        }
        constexpr std::size_t maximum_entries = 4096;
        while (self->entries.size() > maximum_entries) {
            self->entries.pop_front();
        }
    }

    bool saveDocument() {
        if (!document) {
            return false;
        }
        save_error.clear();
        auto path = document->getPath();
        if (path.empty()) {
            const auto directory = project_root / "Content" / "Scenes";
            const auto name = document->getName();
            path = directory / (name + ".scene");
            std::error_code error;
            for (std::size_t suffix = 2; std::filesystem::exists(path, error); ++suffix) {
                path = directory / std::format("{} {}.scene", name, suffix);
            }
            if (error) {
                save_error = error.message();
                log::error(k_log_category, "Cannot choose a scene path: {}", save_error);
                return false;
            }
        }
        if (const auto saved = document->save(path); !saved) {
            save_error = saved.error().message;
            log::error(k_log_category, "Save failed: {}", save_error);
            return false;
        }
        log::info(k_log_category, "Scene saved to {}", path.string());
        next_scan = 0.0;
        return true;
    }

    [[nodiscard]] EditorDocument *activeDocument() const {
        return play_document ? play_document.get() : document.get();
    }

    [[nodiscard]] std::span<const std::filesystem::path> gameModulePaths() const {
        return document ? document->getGameModulePaths() : std::span<const std::filesystem::path>{};
    }

    void stopPlay() {
        play_document.reset();
        play_paused = false;
        step_requested = false;
        rename_target = {};
    }

    void reloadActiveModules() {
        if (gameModulePaths().empty()) {
            return;
        }
        const auto result =
            document->reloadGameModules(gameModulePaths(), project_root / "Saved" / "Recovery", [this] { stopPlay(); });
        rename_target = {};
        if (result) {
            reload_status.clear();
            log::info(k_log_category, "Game modules reloaded");
        } else {
            reload_status = result.error().message;
            log::error(k_log_category, "{}", reload_status);
        }
    }

    void startBuild() {
        const auto &settings = project->getSettings();
        const auto started = project_build.start(project->resolve(settings.build_directory),
                                                 settings.build_configuration, project->getRoot());
        if (!started) {
            reload_status = started.error();
            log::error(k_log_category, "Build could not start: {}", reload_status);
        } else {
            reload_status.clear();
        }
    }

    [[nodiscard]] const char *projectSwitchBlocker() const {
        if (confirm_transition || quit || project_build.isRunning()) {
            return "Finish the current operation before switching projects";
        }
        if (play_document) {
            return "Stop Play before switching projects";
        }
        if (document && document->isRecovering()) {
            return "The active scene is in recovery mode";
        }
        if ((document && document->isDirty()) || tilemap_editor.isDirty() || atlas_editor.isDirty()) {
            return "Save the current scene and edited assets before switching projects";
        }
        if (show_project_settings) {
            return "Save or cancel Project Settings before switching projects";
        }
#if defined(STAR_EDITOR_MODEL_IMPORT)
        if (convex_bake_task.valid()) {
            return "Finish baking convex colliders before switching projects";
        }
#endif
        return nullptr;
    }

    void startNative(NativeRequest request) {
        show_console = focus_console = true;
        if (auto started = project_build.startNative(request); started) {
            native_request = std::move(request);
            reload_status.clear();
        } else {
            reload_status = started.error();
            log::error(k_log_category, "Project command could not start: {}", reload_status);
        }
    }

    // Complete native project operations before any panel borrows the active document for this frame.
    void pollNative(EditorShell &shell) {
        if (!native_request) {
            return;
        }
        const auto status = project_build.poll();
        if (!status) {
            return;
        }
        auto request = std::move(*native_request);
        native_request.reset();
        if (std::exchange(quit_after_build, false)) {
            requestTransition({}, true);
            return;
        }
        if (*status != 0) {
            reload_status = std::format("Project command failed with exit code {}", *status);
            log::error(k_log_category, "{}", reload_status);
            show_console = focus_console = true;
            return;
        }
        if (request.command == NativeCommand::Create) {
            startNative({NativeCommand::Build, std::move(request.project), {}});
        } else if (request.command == NativeCommand::Build) {
            // Only a successful creation followed by a successful build permits automatic module loading.
            if (auto opened = shell.openProject(request.project, true); !opened) {
                reload_status = std::move(opened.error().message);
                log::error(k_log_category, "Project built. Use File > Open Project when ready: {}", reload_status);
                show_console = focus_console = true;
            }
        } else {
            startBuild();
        }
    }

    void pollBuild() {
        if (native_request) {
            return;
        }
        const auto status = project_build.poll();
        if (!status) {
            return;
        }
#if defined(STAR_EDITOR_PACKAGE)
        if (std::exchange(package_running, false)) {
            package_status =
                *status == 0 ? "Package created" : std::format("Packaging failed with exit code {}", *status);
            if (*status == 0) {
                log::info(k_log_category, "{}", package_status);
            } else {
                log::error(k_log_category, "{}", package_status);
            }
            if (std::exchange(quit_after_build, false)) {
                requestTransition({}, true);
            }
            return;
        }
#endif
        if (*status != 0) {
            reload_status = std::format("Build failed with exit code {}", *status);
            log::error(k_log_category, "{}", reload_status);
        }
        if (std::exchange(quit_after_build, false)) {
            requestTransition({}, true);
        } else if (*status == 0) {
            reloadActiveModules();
        }
    }

    void requestQuit() {
        if (project_build.isRunning()) {
            quit_after_build = true;
        } else {
            requestTransition({}, true);
        }
    }

    [[nodiscard]] bool canSave() const { return document && !document->isRecovering() && !play_document; }

    void startPlay() {
        if (auto play = document->createPlayCopy(); play) {
            static_cast<void>((*play)->getScene().setConvexColliderDirectory(project_root / "Content" / "Colliders"));
            play_document = std::move(*play);
            show_viewport = true;
            rename_target = {};
        } else {
            log::error(k_log_category, "Play failed: {}", play.error().message);
        }
    }

    void drawPlayMenu() {
        if (ImGui::MenuItem("Play", nullptr, false, canSave())) {
            startPlay();
        }
        if (ImGui::MenuItem(play_paused ? "Resume" : "Pause", nullptr, false, static_cast<bool>(play_document))) {
            play_paused = !play_paused;
        }
        if (ImGui::MenuItem("Step", nullptr, false, play_document && play_paused)) {
            step_requested = true;
        }
        if (ImGui::MenuItem("Stop", nullptr, false, static_cast<bool>(play_document))) {
            stopPlay();
        }
        ImGui::Separator();
        ImGui::MenuItem("Simulation Camera", nullptr, &simulate);
    }

    void tickPlay(float delta) {
        if (!play_document || (play_paused && !step_requested)) {
            return;
        }
        auto &world = play_document->getScene().getWorld();
        const float elapsed = step_requested ? 1.0F / 60.0F : std::clamp(delta, 0.0F, 0.1F);
        step_requested = false;
        if (const auto ticked = world.tick(elapsed); !ticked) {
            log::error(k_log_category, "PIE stopped after a simulation error ({})", static_cast<int>(ticked.error()));
            stopPlay();
        }
    }

    void finishTransition() {
        stopPlay();
        reload_status.clear();
        if (quit_requested) {
            quit = true;
        } else {
            document = std::move(next_document);
            rename_target = {};
        }
        confirm_transition = false;
    }

    void requestTransition(std::shared_ptr<EditorDocument> replacement, bool close = false) {
        if (confirm_transition) {
            return;
        }
        quit_requested = close;
        next_document = std::move(replacement);
        save_error.clear();
        if ((document && document->isDirty()) || (close && (tilemap_editor.isDirty() || atlas_editor.isDirty()))) {
            confirm_transition = true;
        } else {
            finishTransition();
        }
    }

    [[nodiscard]] std::expected<void, UiError> requestOpenScene(const std::filesystem::path &path) {
        if (confirm_transition) {
            return std::unexpected(UiError{"A scene transition is already pending"});
        }
        auto opened = document ? document->openScene(path) : EditorDocument::open(path);
        if (!opened) {
            return std::unexpected(UiError{std::move(opened.error().message)});
        }
        requestTransition(std::move(*opened));
        return {};
    }

    void drawUnsavedChanges() {
        constexpr const char *title = "Unsaved Changes";
        if (confirm_transition && !ImGui::IsPopupOpen(title)) {
            ImGui::OpenPopup(title);
        }
        if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            return;
        }
        if (document && document->isDirty()) {
            ImGui::Text("Save changes to %s?", document->getName().c_str());
        }
        if (quit_requested && tilemap_editor.isDirty()) {
            ImGui::TextUnformatted("Save changes to the tile map?");
        }
        if (quit_requested && atlas_editor.isDirty()) {
            ImGui::TextUnformatted("Save changes to the sprite atlas?");
        }
        if (!save_error.empty()) {
            ImGui::TextUnformatted(save_error.c_str());
        }
        if (ImGui::Button("Save")) {
            if ((!document || !document->isDirty() || saveDocument()) &&
                (!quit_requested || !tilemap_editor.isDirty() || tilemap_editor.save()) &&
                (!quit_requested || !atlas_editor.isDirty() || atlas_editor.save())) {
                finishTransition();
                ImGui::CloseCurrentPopup();
            } else if (save_error.empty() && quit_requested && tilemap_editor.isDirty()) {
                save_error = tilemap_editor.getStatus();
            } else if (save_error.empty() && quit_requested && atlas_editor.isDirty()) {
                save_error = atlas_editor.getStatus();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard")) {
            finishTransition();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            next_document.reset();
            confirm_transition = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void rescan_content() {
        scenes.clear();
#if defined(STAR_WITH_PROJECT_COOK)
        assets = {};
        prefab.reset();
        preview.reset();
#endif
        tilemaps.clear();
        tilesets.clear();
        atlases.clear();
        const std::filesystem::path root =
            (project_root.empty() ? std::filesystem::path(".") : project_root) / "Content";
        std::error_code error;
        if (!std::filesystem::is_directory(root, error)) {
            return;
        }
        std::filesystem::recursive_directory_iterator iterator(
            root, std::filesystem::directory_options::skip_permission_denied, error);
        if (error) {
            return;
        }
        try {
            for (const auto &entry : iterator) {
                if (!entry.is_regular_file(error)) {
                    continue;
                }
                const auto extension = entry.path().extension();
                if (extension == ".scene" && scenes.size() < 512) {
                    scenes.push_back(entry.path());
                } else if (extension == ".tilemap" && tilemaps.size() < 512) {
                    tilemaps.push_back(entry.path());
                } else if (extension == ".tileset" && tilesets.size() < 512) {
                    tilesets.push_back(entry.path());
                } else if (extension == ".atlas" && atlases.size() < 512) {
                    atlases.push_back(entry.path());
                }
            }
        } catch (...) {
            // A partially listed project is still usable.
        }
#if defined(STAR_WITH_PROJECT_COOK)
        if (project) {
            static_cast<void>(assets.scan(root));
        }
#endif
        std::sort(scenes.begin(), scenes.end());
        std::sort(tilemaps.begin(), tilemaps.end());
        std::sort(tilesets.begin(), tilesets.end());
        std::sort(atlases.begin(), atlases.end());
    }

    void sync_name_buffer(const GameObject *selected) {
        if (selected == nullptr) {
            rename_target = {};
            rename_buffer[0] = '\0';
            return;
        }
        if (rename_target != selected->getGuid()) {
            rename_target = selected->getGuid();
            const std::string &name = selected->getName();
            const std::size_t length = std::min(name.size(), sizeof(rename_buffer) - 1);
            std::memcpy(rename_buffer, name.data(), length);
            rename_buffer[length] = '\0';
        }
    }

    void drawMenuBar() {
        if (!ImGui::BeginMainMenuBar()) {
            return;
        }
        auto *list = ImGui::GetWindowDrawList();
        const auto p = ImGui::GetCursorScreenPos();
        const float y = p.y + ImGui::GetFrameHeight() * 0.5F;
        const auto blue = IM_COL32(75, 175, 255, 255);
        for (float d : {-1.0F, 1.0F}) {
            list->AddTriangleFilled({p.x + 10, y + 11 * d}, {p.x + 6, y}, {p.x + 14, y}, blue);
            list->AddTriangleFilled({p.x + 10 + 10 * d, y}, {p.x + 10, y - 4}, {p.x + 10, y + 4}, blue);
        }
        ImGui::Dummy({24, 0});
        ImGui::SameLine();
        ImGui::TextUnformatted("STAR");
        ImGui::SameLine(0, 20);
        if (ImGui::BeginMenu("File")) {
            const auto *blocker = projectSwitchBlocker();
#if defined(STAR_EDITOR_PACKAGE)
            if (ImGui::MenuItem("New C++ Project...", nullptr, false, !blocker)) {
                project_picker.request(ProjectPicker::Mode::Create);
            }
            if (blocker && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", blocker);
            }
#endif
            if (ImGui::MenuItem("Open Project...", nullptr, false, !blocker)) {
                project_picker.request(ProjectPicker::Mode::Open);
            }
            if (blocker && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", blocker);
            }
            ImGui::Separator();
            if (ImGui::MenuItem("New Scene")) {
                if (auto created = document ? document->newScene("Untitled") : EditorDocument::createEmpty("Untitled");
                    created) {
                    requestTransition(*created);
                } else {
                    log::error(k_log_category, "New scene failed: {}", created.error().message);
                }
            }
            if (ImGui::MenuItem("Save Scene", "Ctrl+S", false, canSave())) {
                saveDocument();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Quit", "Alt+F4")) {
                requestQuit();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit")) {
            auto *active = activeDocument();
            const std::string undo_label =
                active && active->canUndo() ? std::format("Undo {}", active->getUndoName()) : "Undo";
            const std::string redo_label =
                active && active->canRedo() ? std::format("Redo {}", active->getRedoName()) : "Redo";
            if (ImGui::MenuItem(undo_label.c_str(), "Ctrl+Z", false, active && active->canUndo())) {
                if (active->undo()) {
                    rename_target = {};
                }
            }
            if (ImGui::MenuItem(redo_label.c_str(), "Ctrl+Y", false, active && active->canRedo())) {
                if (active->redo()) {
                    rename_target = {};
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Play")) {
            drawPlayMenu();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Project")) {
            if (ImGui::MenuItem("Project Settings", nullptr, &show_project_settings, static_cast<bool>(project)) &&
                show_project_settings) {
                project_draft = project->getSettings();
                project_save_error.clear();
            }
            ImGui::Separator();
            const bool can_reload = !gameModulePaths().empty() && !project_build.isRunning();
#if defined(STAR_EDITOR_PACKAGE)
            if (ImGui::MenuItem("Add C++ Type...", nullptr, false,
                                can_reload && project && canSave() && !show_project_settings &&
                                    !project->getSettings().build_directory.empty())) {
                project_picker.request(ProjectPicker::Mode::AddType, project->getPath());
            }
#endif
            if (ImGui::MenuItem("Reload Game Modules", nullptr, false, can_reload)) {
                reloadActiveModules();
            }
            if (ImGui::MenuItem("Build and Reload", nullptr, false,
                                can_reload && project && !project->getSettings().build_directory.empty())) {
                startBuild();
            }
#if defined(STAR_EDITOR_PACKAGE)
            if (ImGui::MenuItem("Build and Package...", nullptr, false, static_cast<bool>(project))) {
                show_package = true;
            }
#endif
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            ImGui::MenuItem("Scene", nullptr, &show_viewport, static_cast<bool>(scene_viewport));
            ImGui::MenuItem("Hierarchy", nullptr, &show_hierarchy);
            ImGui::MenuItem("Inspector", nullptr, &show_inspector);
            ImGui::MenuItem("Content", nullptr, &show_content);
            ImGui::MenuItem("Console", nullptr, &show_console);
            ImGui::MenuItem("Statistics", nullptr, &show_stats);
            ImGui::Separator();
            for (auto &[id, ext] : extensions)
                ImGui::MenuItem(id.c_str(), nullptr, &ext.visible);
            ImGui::Separator();
            if (ImGui::MenuItem("Reset Layout"))
                scheduleLayout(studioLayout);
            if (ImGui::MenuItem("Debug Layout"))
                scheduleLayout(reviewLayout);
            if (ImGui::MenuItem("Reload Layout File", nullptr, false, !layout_file.empty()))
                reloadLayout();
            ImGui::MenuItem("ImGui Demo", nullptr, &show_demo);
            ImGui::EndMenu();
        }
        if (viewWidth() > 700) {
            const auto title = project ? project->getSettings().name : project_root.filename().string();
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(), viewWidth() - ImGui::CalcTextSize(title.c_str()).x - 24));
            ImGui::TextDisabled("%s", title.c_str());
        }
        ImGui::EndMainMenuBar();
    }

    static float viewWidth() { return ImGui::GetMainViewport()->Size.x; }

    void drawStatus(ImGuiViewport *viewport, const EditorShellStatus &status) {
        if (ImGui::BeginViewportSideBar("##Status", viewport, ImGuiDir_Down, ImGui::GetFrameHeight() + 6,
                                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                                            ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::SetCursorPos({10, 3});
            if (ImGui::Button("Content  Ctrl+Space"))
                focus_content = true;
            ImGui::SameLine();
            if (ImGui::Button("Output Log")) {
                show_console = true;
                focus_console = true;
            }
            ImGui::SameLine(0, 18);
            ImGui::AlignTextToFramePadding();
            if (!layout_error.empty()) {
                ImGui::TextColored({1, .58F, .28F, 1}, "Layout error");
                ImGui::SetItemTooltip("%s", layout_error.c_str());
            } else if (auto *active = activeDocument()) {
                ImGui::TextDisabled("Objects   %zu     /     Selected   %zu",
                                    static_cast<std::size_t>(active->getScene().getObjectCount()),
                                    active->getSelection().size());
            }
            if (viewWidth() > 780) {
                const auto stats = std::format("{:.0f} FPS     {:.2f} ms     {} x {}", status.fps, status.frame_time_ms,
                                               status.width, status.height);
                ImGui::SameLine(viewWidth() - ImGui::CalcTextSize(stats.c_str()).x - 20);
                ImGui::TextDisabled("%s", stats.c_str());
                ImGui::SetItemTooltip("%s", std::string(status.device_name).c_str());
            }
        }
        ImGui::End();
    }

    bool focus_content = false;
    bool focus_console = false;
    void drawToolbar(ImGuiViewport *viewport) {
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
        const float height = ImGui::GetFrameHeight() + 14.0F;
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
        if (ImGui::BeginViewportSideBar("##EditorToolbar", viewport, ImGuiDir_Up, height, flags)) {
            ImGui::SetCursorPos({12.0F, 7.0F});
            ImGui::BeginDisabled(!canSave());
            if (ImGui::Button("Save Scene")) {
                saveDocument();
            }
            ImGui::SetItemTooltip("Ctrl+S");
            ImGui::EndDisabled();
            if (viewWidth() > 780) {
                auto *active = activeDocument();
                ImGui::SameLine();
                ImGui::BeginDisabled(!active || !active->canUndo());
                if (ImGui::Button("Undo") && active->undo())
                    rename_target = {};
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(!active || !active->canRedo());
                if (ImGui::Button("Redo") && active->redo())
                    rename_target = {};
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(!active || active->isRecovering());
                if (active) {
                    drawCreateObject(*active, "+ Object");
                } else {
                    ImGui::Button("+ Object");
                }
                ImGui::EndDisabled();
            }
            ImGui::SameLine(std::max(ImGui::GetItemRectMax().x - viewport->Pos.x + 18, viewWidth() * 0.5F - 130));
            ImGui::BeginDisabled(!canSave());
            ImGui::PushStyleColor(ImGuiCol_Button, {0.09F, 0.47F, 0.32F, 1.0F});
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.12F, 0.58F, 0.40F, 1.0F});
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.14F, 0.31F, 0.46F, 1.0F});
            if (ImGui::Button("  Play  ")) {
                startPlay();
            }
            ImGui::PopStyleColor(3);
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!play_document);
            const float pause_width = ImGui::CalcTextSize("Resume").x + 2.0F * ImGui::GetStyle().FramePadding.x;
            if (ImGui::Button(play_paused ? "Resume" : "Pause", {pause_width, 0.0F})) {
                play_paused = !play_paused;
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!play_paused);
            if (ImGui::Button("Step")) {
                step_requested = true;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Stop")) {
                stopPlay();
            }
            ImGui::EndDisabled();

            ImGui::SameLine(0.0F, 20.0F);
            ImGui::AlignTextToFramePadding();
            if (project_build.isRunning()) {
                ImGui::TextDisabled("%s", quit_after_build ? "Closing after build" : "Building...");
            } else if (document && document->isRecovering()) {
                ImGui::TextColored({0.98F, 0.54F, 0.48F, 1.0F}, "Recovery");
            } else if (play_document) {
                ImGui::TextColored({0.98F, 0.76F, 0.42F, 1.0F}, "%s", play_paused ? "Paused" : "Playing");
            } else {
                ImGui::TextDisabled("Edit Mode");
            }
            if (document) {
                ImGui::SameLine(0.0F, 14.0F);
                ImGui::Text("%s%s", document->getName().c_str(), document->isDirty() ? " *" : "");
            }
            if (!reload_status.empty() || !save_error.empty()) {
                ImGui::SameLine(0.0F, 14.0F);
                ImGui::TextColored({0.98F, 0.54F, 0.48F, 1.0F}, "%s",
                                   reload_status.empty() ? "Save failed" : "Build / reload failed");
                ImGui::SetItemTooltip("%s", reload_status.empty() ? save_error.c_str() : reload_status.c_str());
            }
        }
        ImGui::End();
        ImGui::PopStyleColor();
    }

    std::map<std::string, bool *> panelFlags() {
        std::map<std::string, bool *> flags{{"Scene", &show_viewport},      {"Console", &show_console},
                                            {"Statistics", &show_stats},    {"Hierarchy", &show_hierarchy},
                                            {"Inspector", &show_inspector}, {"Content", &show_content}};
        for (auto &[id, ext] : extensions)
            flags.emplace(id, &ext.visible);
        return flags;
    }

    bool scheduleLayout(std::string_view markup) {
        auto parsed = LayoutParser(markup).parse();
        if (!parsed) {
            layout_error = parsed.error();
            return false;
        }
        auto flags = panelFlags();
        const auto validate = [&](auto &self, const DockLayout &node) -> bool {
            for (const auto &id : node.panels) {
                if (!flags.contains(id)) {
                    layout_error = "Unknown panel: " + id;
                    return false;
                }
            }
            for (const auto &child : node.children)
                if (!self(self, child))
                    return false;
            return true;
        };
        if (!validate(validate, *parsed))
            return false;
        pending_layout = std::move(*parsed);
        layout_error.clear();
        return true;
    }

    void reloadLayout() {
        std::ifstream file(layout_file, std::ios::binary);
        std::string source(65537, '\0');
        if (!file || file.read(source.data(), source.size()).bad()) {
            layout_error = "Cannot read " + layout_file.string();
        } else {
            source.resize(static_cast<std::size_t>(file.gcount()));
            if (scheduleLayout(source))
                return;
        }
        log::error(k_log_category, "Layout: {}", layout_error);
    }

    void buildLayout(ImGuiID root, const DockLayout &layout) {
        auto flags = panelFlags();
        for (auto &[id, visible] : flags)
            *visible = false;
        ImGui::DockBuilderRemoveNode(root);
        ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(root, ImGui::GetMainViewport()->WorkSize);
        const auto dock = [&](auto &self, ImGuiID target, const DockLayout &node) -> void {
            if (node.kind == DockLayout::Kind::Tabs) {
                short order = 0;
                for (const auto &id : node.panels) {
                    *flags.at(id) = true;
                    ImGui::DockBuilderDockWindow(id.c_str(), target);
                    if (auto *window = ImGui::FindWindowByName(id.c_str()))
                        window->DockOrder = order;
                    else if (auto *settings = ImGui::FindWindowSettingsByID(ImHashStr(id.c_str())))
                        settings->DockOrder = order;
                    ++order;
                }
                ImGui::DockBuilderGetNode(target)->SelectedTabId =
                    ImHashStr("#TAB", 0, ImHashStr(node.panels.front().c_str()));
                return;
            }
            // The remainder keeps ImGui's central node and absorbs resizing.
            ImGuiID first = 0, second = 0;
            const bool row = node.kind == DockLayout::Kind::Row;
            const float fraction = static_cast<float>(node.percent) / 100.0F;
            if (node.children[0].contains("Scene"))
                ImGui::DockBuilderSplitNode(target, row ? ImGuiDir_Right : ImGuiDir_Down, 1.0F - fraction, &second,
                                            &first);
            else
                ImGui::DockBuilderSplitNode(target, row ? ImGuiDir_Left : ImGuiDir_Up, fraction, &first, &second);
            self(self, first, node.children[0]);
            self(self, second, node.children[1]);
        };
        dock(dock, root, layout);
        ImGui::DockBuilderFinish(root);
    }

    void drawExtensions(const EditorShellStatus &status) {
        PanelUi ui;
        for (auto &[id, ext] : extensions) {
            if (!ext.visible)
                continue;
            ImGui::SetNextWindowSize({350, 300}, ImGuiCond_FirstUseEver);
            if (ImGui::Begin(id.c_str(), &ext.visible)) {
                try {
                    ext.draw(ui, activeDocument(), status);
                } catch (...) {
                    ext.visible = false;
                    log::error(k_log_category, "Panel {} failed and was closed", id);
                }
            }
            ImGui::End();
        }
    }

    void drawCreateObject(EditorDocument &active, const char *label) {
        ImGui::PushID(label);
        if (ImGui::Button(label)) {
            if (active.getScene().getWorld().getRegisteredGameObjectNames().empty()) {
                active.execute(std::make_unique<CreateObjectCommand>("Object"));
            } else {
                ImGui::OpenPopup("ObjectType");
            }
        }
        if (ImGui::BeginPopup("ObjectType")) {
            if (ImGui::MenuItem("GameObject")) {
                active.execute(std::make_unique<CreateObjectCommand>("Object"));
            }
            for (const auto &type : active.getScene().getWorld().getRegisteredGameObjectNames()) {
                if (ImGui::MenuItem(type.c_str())) {
                    const auto name = type.substr(type.find_last_of(':') + 1);
                    active.execute(std::make_unique<CreateObjectCommand>(name, Guid{}, type));
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }

    void draw_hierarchy() {
        if (!show_hierarchy) {
            return;
        }
        if (!ImGui::Begin("Hierarchy", &show_hierarchy)) {
            ImGui::End();
            return;
        }
        if (auto *active = activeDocument()) {
            ImGui::BeginDisabled(active->isRecovering());
            drawCreateObject(*active, "Create Object");
#if defined(STAR_WITH_PROJECT_COOK)
            if (project && !play_document && active->findSelected()) {
                if (ImGui::Button("Save as Prefab...")) {
                    ImGui::OpenPopup("Save Prefab");
                }
                if (ImGui::BeginPopup("Save Prefab")) {
                    ImGui::InputText("Asset name", &prefab_name);
                    const bool valid =
                        !prefab_name.empty() &&
                        prefab_name.find_first_not_of(
                            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos;
                    ImGui::BeginDisabled(!valid);
                    if (ImGui::Button("Save in Content")) {
                        auto result = createPrefabAsset(active->getScene(), active->findSelected()->getHandle(),
                                                        project_root / "Content" / (prefab_name + ".prefab"));
                        if (result) {
                            next_scan = 0;
                            ImGui::CloseCurrentPopup();
                        } else {
                            log::error(k_log_category, "{}", result.error().message);
                        }
                    }
                    ImGui::EndDisabled();
                    ImGui::EndPopup();
                }
            }
#endif
            ImGui::EndDisabled();
            ImGui::Separator();
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##hierarchy-search", "Find object...", &hierarchy_search);
            Scene &scene = active->getScene();
            std::map<Guid, std::vector<const GameObject *>> children;
            for (const ObjectHandle handle : scene.getObjects()) {
                if (const auto *object = scene.findObject(handle)) {
                    if (!matchesSearch(object->getName(), hierarchy_search))
                        continue;
                    const auto *parent = hierarchy_search.empty() ? object->getParent() : nullptr;
                    children[parent ? parent->getGuid() : Guid{}].push_back(object);
                }
            }
            if (children.empty()) {
                ImGui::TextDisabled("No matching objects");
            } else {
                std::unique_ptr<EditorCommand> action;
                drawHierarchyChildren(*active, children, {}, action);
                if (action) {
                    active->execute(std::move(action));
                    rename_target = {};
                }
            }
        } else {
            ImGui::TextDisabled("No scene open");
        }
        ImGui::End();
    }

    void drawHierarchyChildren(EditorDocument &active, const std::map<Guid, std::vector<const GameObject *>> &children,
                               const Guid &parent, std::unique_ptr<EditorCommand> &action) {
        const auto siblings = children.find(parent);
        if (siblings == children.end()) {
            return;
        }
        for (const GameObject *object : siblings->second) {
            const Guid guid = object->getGuid();
            const auto &selection = active.getSelection();
            ImGuiTreeNodeFlags flags =
                ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding;
            if (!children.contains(guid)) {
                flags |= ImGuiTreeNodeFlags_Leaf;
            }
            if (std::find(selection.begin(), selection.end(), guid) != selection.end()) {
                flags |= ImGuiTreeNodeFlags_Selected;
            }
            const std::string id = guid.toString();
            ImGui::PushID(id.c_str());
            const bool expanded = ImGui::TreeNodeEx("object", flags, "%s", object->getName().c_str());
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                active.select(guid, ImGui::GetIO().KeyCtrl);
                rename_target = {};
            }
            if (ImGui::BeginPopupContextItem("Object Actions")) {
                if (ImGui::MenuItem("Duplicate", nullptr, false, !active.isRecovering())) {
                    action = std::make_unique<InsertSubtreeCommand>(guid);
                }
                if (ImGui::MenuItem("Delete Object", nullptr, false, !active.isRecovering())) {
                    action = std::make_unique<DeleteObjectCommand>(guid);
                }
                ImGui::EndPopup();
            }
            if (expanded) {
                drawHierarchyChildren(active, children, guid, action);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }

    void pushPropertyCommand(EditorDocument &target, reflect::TypeId component, const std::vector<std::string> &path,
                             std::string text) {
        auto batch = std::make_unique<BatchCommand>();
        for (const auto guid : target.getSelection()) {
            if (!resolveProperty(target.getScene(), guid, component, path)) {
                log::warning(k_log_category, "Selection does not share this property");
                return;
            }
            batch->add(std::make_unique<SetPropertyCommand>(guid, component, path, text));
        }
        target.execute(std::move(batch));
    }

    static bool beginAxes(const reflect::TypeInfo &type) {
        const auto fields = type.properties;
        if (fields.size() < 2 || fields.size() > 4 ||
            ImGui::GetContentRegionAvail().x < 75.0F * static_cast<float>(fields.size()))
            return false;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const auto &field = fields[i];
            if (field.name != std::string_view("xyzw").substr(i, 1) ||
                field.kind != reflect::PropertyKind::FloatingPoint || field.container || !field.get_mutable)
                return false;
        }
        return ImGui::BeginTable("##axes", static_cast<int>(fields.size()),
                                 ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadInnerX);
    }

    void drawProperties(EditorDocument &target, reflect::TypeId component, const reflect::TypeInfo &type, void *value,
                        std::vector<std::string> &path) {
        const bool axes = beginAxes(type);
        for (const reflect::PropertyInfo &property : type.properties) {
            const std::string name(property.name);
            path.push_back(name);
            void *member = property.get_mutable ? property.get_mutable(value) : nullptr;
            if (member == nullptr) {
                path.pop_back();
                continue;
            }
            const reflect::TypeInfo *nested = property.nestedType();
            if (property.container != nullptr) {
                drawPropertyLabel(name);
                ImGui::TextDisabled("%zu items", property.container->size(member));
                path.pop_back();
                continue;
            }
            switch (property.kind) {
            case reflect::PropertyKind::Boolean: {
                bool current = *static_cast<bool *>(member);
                const bool read_only = reflect::hasFlag(property.flags, reflect::PropertyFlags::ReadOnly);
                ImGui::BeginDisabled(read_only);
                ImGui::PushID(name.c_str());
                drawPropertyLabel(name);
                if (ImGui::Checkbox("##value", &current)) {
                    pushPropertyCommand(target, component, path, current ? "true" : "false");
                }
                ImGui::PopID();
                ImGui::EndDisabled();
                break;
            }
            case reflect::PropertyKind::FloatingPoint:
            case reflect::PropertyKind::SignedInteger:
            case reflect::PropertyKind::UnsignedInteger:
            case reflect::PropertyKind::String: {
                const std::string current = property.format_scalar ? property.format_scalar(member) : "";
                if (axes) {
                    ImGui::TableNextColumn();
                    const ImVec4 tint = name == "x"   ? ImVec4{1, .44F, .42F, 1}
                                        : name == "y" ? ImVec4{.45F, .85F, .58F, 1}
                                        : name == "z" ? ImVec4{.42F, .69F, 1, 1}
                                                      : ImVec4{.8F, .8F, .8F, 1};
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(tint, "%s", name.c_str());
                    ImGui::SameLine(0, 4);
                } else
                    drawPropertyLabel(name);
                if (reflect::hasFlag(property.flags, reflect::PropertyFlags::ReadOnly) || !property.parse_scalar) {
                    ImGui::TextDisabled("%s", current.c_str());
                    ImGui::SetItemTooltip("%s", current.c_str());
                    break;
                }
                std::string input = current;
                ImGui::PushID(name.c_str());
                ImGui::SetNextItemWidth(-1.0F);
                if (ImGui::InputText("##value", &input, ImGuiInputTextFlags_EnterReturnsTrue) && current != input) {
                    pushPropertyCommand(target, component, path, input);
                }
                ImGui::PopID();
                break;
            }
            case reflect::PropertyKind::Reflected: {
                if (nested == nullptr) {
                    drawPropertyLabel(name);
                    ImGui::TextDisabled("Unknown type");
                    break;
                }
                if (nested->kind == reflect::TypeKind::Enum) {
                    std::uint64_t enum_value = 0;
                    if (nested->enum_ops.get != nullptr) {
                        enum_value = nested->enum_ops.get(member);
                    }
                    const auto current =
                        std::ranges::find(nested->enum_entries, enum_value, &reflect::EnumEntry::value);
                    drawPropertyLabel(name);
                    if (current == nested->enum_entries.end() || nested->enum_ops.get == nullptr ||
                        nested->enum_ops.set == nullptr ||
                        reflect::hasFlag(property.flags, reflect::PropertyFlags::ReadOnly)) {
                        const std::string label = current == nested->enum_entries.end() ? std::format("{}", enum_value)
                                                                                        : std::string(current->name);
                        ImGui::TextDisabled("%s", label.c_str());
                    } else {
                        ImGui::PushID(name.c_str());
                        ImGui::SetNextItemWidth(-1.0F);
                        if (ImGui::BeginCombo("##value", std::string(current->name).c_str())) {
                            for (const auto &entry : nested->enum_entries) {
                                if (ImGui::Selectable(std::string(entry.name).c_str(), &entry == &*current) &&
                                    &entry != &*current) {
                                    pushPropertyCommand(target, component, path, std::string(entry.name));
                                }
                                if (&entry == &*current) {
                                    ImGui::SetItemDefaultFocus();
                                }
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::PopID();
                    }
                } else if (nested->kind == reflect::TypeKind::Struct) {
                    if (ImGui::TreeNodeEx(name.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                        ImGui::BeginDisabled(reflect::hasFlag(property.flags, reflect::PropertyFlags::ReadOnly));
                        drawProperties(target, component, *nested, member, path);
                        ImGui::EndDisabled();
                        ImGui::TreePop();
                    }
                } else {
                    drawPropertyLabel(name);
                    ImGui::TextDisabled("%s", std::string(nested->name).c_str());
                }
                break;
            }
            }
            path.pop_back();
        }
        if (axes)
            ImGui::EndTable();
    }

    void draw_inspector() {
        if (!show_inspector) {
            return;
        }
        if (!ImGui::Begin("Inspector", &show_inspector)) {
            ImGui::End();
            return;
        }
        auto *active = activeDocument();
        if (play_document) {
            ImGui::TextWrapped("Runtime changes apply to this play session.");
        }
        GameObject *selected = active ? active->findSelected() : nullptr;
        if (selected == nullptr) {
            ImGui::SeparatorText("Scene overview");
            if (active) {
                ImGui::TextUnformatted(active->getName().c_str());
                ImGui::TextDisabled("Objects   %zu", static_cast<std::size_t>(active->getScene().getObjectCount()));
                ImGui::Spacing();
                ImGui::TextWrapped("Select an object in the hierarchy or viewport to edit its components.");
                ImGui::SeparatorText("Viewport controls");
                ImGui::TextDisabled("W / E / R      Move, rotate, scale");
                ImGui::TextDisabled("F                    Focus selection");
                ImGui::TextDisabled("RMB + WASD    Fly camera");
            }
            ImGui::End();
            return;
        }
        const Guid object = selected->getGuid();
        const auto selection_id = object.toString();
        ImGui::PushID(selection_id.c_str());
        sync_name_buffer(selected);
        ImGui::TextUnformatted("Object Name");
        ImGui::BeginDisabled(active->isRecovering());
        ImGui::SetNextItemWidth(-1.0F);
        if (ImGui::InputText("##name", rename_buffer, sizeof(rename_buffer), ImGuiInputTextFlags_EnterReturnsTrue)) {
            active->execute(std::make_unique<RenameObjectCommand>(selected->getGuid(), rename_buffer));
            rename_target = {};
        }
        ImGui::EndDisabled();
        ImGui::TextDisabled("Object ID %.8s", selection_id.c_str());
        ImGui::SetItemTooltip("%s", selection_id.c_str());
        if (active->getSelection().size() > 1) {
            ImGui::TextWrapped("Editing shared fields on %zu objects. Showing first values.",
                               active->getSelection().size());
        }
        const auto *current_parent = selected->getParent();
        if (ImGui::BeginCombo("Parent", current_parent ? current_parent->getName().c_str() : "Scene root")) {
            if (ImGui::Selectable("Scene root", !current_parent) && current_parent) {
                active->execute(std::make_unique<ReparentCommand>(object, Guid{}));
            }
            for (const auto candidate : active->getScene().getObjects()) {
                const auto *parent = active->getScene().findObject(candidate);
                auto *ancestor = parent;
                while (ancestor && ancestor != selected) {
                    ancestor = ancestor->getParent();
                }
                if (!parent || ancestor) {
                    continue;
                }
                ImGui::PushID(parent->getGuid().toString().c_str());
                if (ImGui::Selectable(parent->getName().c_str(), parent == current_parent) &&
                    parent != current_parent) {
                    active->execute(std::make_unique<ReparentCommand>(object, parent->getGuid()));
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (play_document && document->getScene().findObject(selected->getGuid()) && ImGui::Button("Keep Transform")) {
            document->execute(std::make_unique<SetTransformCommand>(selected->getGuid(), selected->getTransform()));
        }

        Scene &scene = active->getScene();
        const ObjectHandle handle = selected->getHandle();
#if defined(STAR_WITH_PROJECT_COOK)
        const auto link = prefabLink(scene, handle);
        if (!play_document && link && project) {
            if (const auto *location = assets.findAsset(link->asset)) {
                if (!prefab || prefab->link.asset != link->asset) {
                    auto source = inspectPrefab(scene.getWorld(), project_root / "Content" / location->source);
                    if (source) {
                        prefab = std::move(*source);
                    }
                }
                ImGui::TextWrapped("Prefab  %s", location->source.string().c_str());
            } else {
                ImGui::TextDisabled("Missing prefab source");
            }
        }
#endif
        std::optional<reflect::TypeId> removal;
        ImGui::SeparatorText("Components");
        const float footer_height = ImGui::GetFrameHeightWithSpacing();
        if (ImGui::BeginChild("Components", {0.0F, -footer_height})) {
            for (const reflect::TypeId component : scene.getComponentTypes(handle)) {
                const reflect::TypeInfo *type = scene.findComponentType(component);
                void *value = scene.findComponent(handle, component);
                if (type == nullptr || value == nullptr) {
                    continue;
                }
                ImGui::PushID(std::string(type->name).c_str());
                const bool removable = !active->isRecovering() && component != componentTypeId<Transform>();
                const bool expanded =
                    ImGui::CollapsingHeader(componentLabel(*type).c_str(), ImGuiTreeNodeFlags_DefaultOpen);
                if (ImGui::BeginPopupContextItem("Component Actions")) {
                    if (ImGui::MenuItem("Remove Component", nullptr, false, removable)) {
                        removal = component;
                    }
                    ImGui::EndPopup();
                }
                if (expanded && !removal) {
                    std::vector<std::string> path;
                    drawProperties(*active, component, *type, value, path);
                    if (ImGui::TreeNode("Field values")) {
                        const auto snapshot = serialization::captureObject(*type, value);
                        for (const auto &field : type->properties) {
                            const std::string name(field.name);
                            if (!snapshot || !snapshot->fields.contains(name) ||
                                reflect::hasFlag(field.flags, reflect::PropertyFlags::ReadOnly)) {
                                continue;
                            }
                            ImGui::PushID(name.c_str());
                            const auto edit = [&](std::optional<serialization::ArchiveValue> next) {
                                auto batch = std::make_unique<BatchCommand>();
                                for (const auto guid : active->getSelection()) {
                                    batch->add(std::make_unique<EditFieldCommand>(guid, component, name, next));
                                }
                                active->execute(std::move(batch));
                            };
                            if (ImGui::SmallButton("Reset")) {
                                edit({});
                            }
                            ImGui::SameLine();
                            ImGui::TextUnformatted(name.c_str());
#if defined(STAR_WITH_PROJECT_COOK)
                            if (!play_document && link && prefab && prefab->link.asset == link->asset &&
                                prefab->link.source == link->source && prefab->components.contains(component) &&
                                active->getSelection().size() == 1) {
                                const auto &base = prefab->components.at(component).fields;
                                const auto &current = snapshot->fields.at(name);
                                if (base.contains(name) && base.at(name) != current) {
                                    ImGui::TextColored({1.F, .76F, .33F, 1.F}, "Override");
                                    ImGui::SameLine();
                                    if (ImGui::SmallButton("Revert")) {
                                        edit(base.at(name));
                                    }
                                    ImGui::SameLine();
                                    if (ImGui::SmallButton("Apply to Prefab")) {
                                        active->execute(std::make_unique<ApplyPrefabFieldCommand>(*prefab, component,
                                                                                                  name, current));
                                        next_scan = 0;
                                    }
                                }
                            }
#endif
                            if (field.container || field.kind == reflect::PropertyKind::String) {
                                if (auto yaml = serialization::writeYamlValue(snapshot->fields.at(name))) {
                                    ImGui::SetNextItemWidth(-1);
                                    if (ImGui::InputTextMultiline("##yaml", &*yaml, {0, 65},
                                                                  ImGuiInputTextFlags_EnterReturnsTrue |
                                                                      ImGuiInputTextFlags_CtrlEnterForNewLine)) {
                                        if (auto parsed = serialization::readYamlValue(*yaml)) {
                                            edit(std::move(*parsed));
                                        } else {
                                            log::warning(k_log_category, "Invalid YAML for {}", name);
                                        }
                                    }
                                }
                            }
                            ImGui::PopID();
                        }
                        ImGui::TreePop();
                    }
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        std::optional<reflect::TypeId> pending_component;
        ImGui::BeginDisabled(active->isRecovering());
        ImGui::SetNextItemWidth(-1.0F);
        if (ImGui::BeginCombo("##AddComponent", "Add Component", ImGuiComboFlags_HeightLarge)) {
            std::vector<const reflect::TypeInfo *> available;
            for (const auto id : scene.getRegisteredComponentTypes()) {
                if (std::as_const(scene).findComponent(handle, id) == nullptr) {
                    available.push_back(scene.findComponentType(id));
                }
            }
            std::ranges::sort(available, {}, &reflect::TypeInfo::name);
            for (const auto *type : available) {
                ImGui::PushID(std::string(type->name).c_str());
                if (ImGui::Selectable(componentLabel(*type).c_str())) {
                    pending_component = type->id;
                }
                ImGui::SetItemTooltip("%s", std::string(type->name).c_str());
                ImGui::PopID();
            }
            if (available.empty()) {
                ImGui::TextDisabled("No components available");
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        ImGui::PopID();
        ImGui::End();
        if (removal && !active->isRecovering()) {
            active->execute(std::make_unique<RemoveComponentCommand>(object, *removal));
        } else if (pending_component && !active->isRecovering()) {
            active->execute(std::make_unique<AddComponentCommand>(object, *pending_component));
        }
    }

#if defined(STAR_EDITOR_MODEL_IMPORT)
    void drawConvexBake(bool open) {
        if (open) {
            ImGui::OpenPopup("Bake Convex Collider");
        }
        if (!ImGui::BeginPopupModal("Bake Convex Collider", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            return;
        }
        if (convex_bake_task.valid() &&
            convex_bake_task.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                convex_bake_status = convex_bake_task.get();
            } catch (const std::exception &error) {
                convex_bake_status = error.what();
            }
        }
        ImGui::TextUnformatted(convex_bake_name.c_str());
        ImGui::BeginDisabled(convex_bake_task.valid());
        auto &settings = convex_bake_settings;
        ImGui::InputFloat("Concavity", &settings.concavity, 0.01F, 0.05F, "%.3f");
        constexpr std::uint32_t step = 1;
        ImGui::InputScalar("Max Hulls", ImGuiDataType_U32, &settings.max_hulls, &step);
        ImGui::InputScalar("Max Vertices per Hull", ImGuiDataType_U32, &settings.max_vertices_per_hull, &step);
        ImGui::InputScalar("Samples", ImGuiDataType_U32, &settings.samples, &step);
        ImGui::InputScalar("Search Nodes", ImGuiDataType_U32, &settings.search_nodes, &step);
        ImGui::InputScalar("Search Iterations", ImGuiDataType_U32, &settings.search_iterations, &step);
        ImGui::InputScalar("Search Depth", ImGuiDataType_U32, &settings.search_depth, &step);
        ImGui::InputScalar("Seed", ImGuiDataType_U32, &settings.seed, &step);
        if (ImGui::Button("Bake")) {
            try {
                convex_bake_task = scene_viewport->bakeCollider(convex_bake_asset, settings);
                convex_bake_status = "Baking convex hulls...";
            } catch (const std::exception &error) {
                convex_bake_status = error.what();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Close")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 450.0F);
        ImGui::TextUnformatted(convex_bake_status.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
#endif

    bool assetItem(const std::filesystem::path &path, const char *kind, ImU32 tint, bool selected = false) {
        const auto label = path.filename().string();
        if (!grid)
            return ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick);
        constexpr float width = 132;
        if (asset_count++ && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= asset_right)
            ImGui::SameLine();
        auto pos = ImGui::GetCursorScreenPos();
        auto *list = ImGui::GetWindowDrawList();
        const auto point = [pos](float x, float y) { return ImVec2(pos.x + x, pos.y + y); };
        list->AddRectFilled(pos, point(width, 96), ImGui::GetColorU32(ImGuiCol_Button), 5);
        const bool hit = ImGui::Selectable("##asset", selected, ImGuiSelectableFlags_AllowDoubleClick, {width, 96});
        list->AddRectFilled(pos, point(width, 3), tint);
        list->AddRectFilled(point(12, 14), point(28, 34), tint, 2);
        list->AddLine(point(16, 21), point(24, 21), IM_COL32(24, 30, 40, 255), 2);
        list->AddLine(point(16, 26), point(22, 26), IM_COL32(24, 30, 40, 255), 2);
        list->AddText(point(36, 16), tint, kind);
        list->PushClipRect(point(8, 42), point(width - 6, 94), true);
        list->AddText(point(10, 48), ImGui::GetColorU32(ImGuiCol_Text), path.stem().string().c_str());
        list->AddText(point(10, 70), ImGui::GetColorU32(ImGuiCol_TextDisabled), path.extension().string().c_str());
        list->PopClipRect();
        return hit;
    }

#if defined(STAR_WITH_PROJECT_COOK)
    void drawAssetTools() {
        if (!project || !document || play_document || !ImGui::CollapsingHeader("Asset tools")) {
            return;
        }
        const auto *location = assets.findAsset(selected_asset);
        const auto label = location ? location->source.generic_string() : "Choose source";
        if (ImGui::BeginCombo("Asset", label.c_str())) {
            for (const auto &path : assets.getSources()) {
                const auto id = assets.findMeta(path)->guid;
                if (ImGui::Selectable(path.generic_string().c_str(), selected_asset == id)) {
                    selected_asset = id;
                    move_destination = path.generic_string();
                    asset_report.clear();
                }
            }
            ImGui::EndCombo();
        }
        if (!location || assets.findMeta(location->source)->guid != selected_asset) {
            return;
        }
        ImGui::TextWrapped("%s", selected_asset.toString().c_str());
        ImGui::InputText("Destination", &move_destination);
        ImGui::BeginDisabled(document->isDirty() || project_build.isRunning() ||
                             project_root / "Content" / location->source == document->getPath());
        if (ImGui::Button("Move / Rename")) {
            const auto moved = moveAsset(*project, selected_asset, move_destination);
            asset_report = moved ? "Moved with metadata" : moved.error().message;
            next_scan = 0;
            if (moved && scene_viewport) {
                scene_viewport->refreshAssets();
            }
        }
        ImGui::EndDisabled();
        if (ImGui::Button("Reimport and preview")) {
            const auto imported = reimportAsset(*project, document->getScene().getWorld(), selected_asset);
            if (imported) {
                asset_report = std::format("{} ({} bytes)", imported->type, imported->bytes.size());
                if (imported->type == "Texture") {
                    if (const auto texture = readTextureAsset(imported->bytes)) {
                        for (const auto &row : describeTexture(*texture).rows) {
                            asset_report += "\n" + row;
                        }
                    }
                }
                if (scene_viewport) {
                    scene_viewport->refreshAssets();
                }
                next_scan = 0;
            } else {
                asset_report = "Reimport failed at " + imported.error().field;
            }
        }
        if (ImGui::Button("Check references before deletion")) {
            const auto refs = findAssetReferences(*project, document->getScene(), selected_asset);
            asset_report = refs ? "GUID references (also check path references)" : refs.error().message;
            if (refs) {
                asset_report += std::format("  {}", refs->size());
                for (const auto &path : *refs) {
                    asset_report += "\n" + path.generic_string();
                }
            }
        }
        ImGui::TextWrapped("%s", asset_report.c_str());
    }
#endif

    int asset_count = 0;
    float asset_right = 0;
    void drawContent() {
        if (!show_content)
            return;
        if (!ImGui::Begin("Content", &show_content)) {
            ImGui::End();
            return;
        }
        if (ImGui::Button("Refresh")) {
            next_scan = 0.0;
            if (scene_viewport) {
                scene_viewport->refreshAssets();
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Content /");
        ImGui::SetItemTooltip("%s", (project_root / "Content").string().c_str());
        if (ImGui::GetContentRegionAvail().x > 450)
            ImGui::SameLine();
        const char *types[] = {"All assets", "Scenes", "Tile Maps", "Tilesets", "Atlases", "Models", "Prefabs"};
        ImGui::SetNextItemWidth(125);
        ImGui::Combo("##asset-type", &asset_type, types, IM_ARRAYSIZE(types));
        ImGui::SameLine();
        if (ImGui::Button(grid ? "List" : "Grid"))
            grid = !grid;
        if (ImGui::GetContentRegionAvail().x > 340)
            ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##asset-search", "Search by name or path...", &content_search);
        ImGui::Separator();
#if defined(STAR_WITH_PROJECT_COOK)
        drawAssetTools();
#endif
        ImGui::BeginChild("assets");
        asset_count = 0;
        asset_right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        int matches = 0;
        const auto accept = [&](int type, const std::filesystem::path &path) {
            if ((asset_type && asset_type != type) || !matchesSearch(path.generic_string(), content_search))
                return false;
            ++matches;
            return true;
        };
#if defined(STAR_WITH_PROJECT_COOK)
        if (project && document && !play_document) {
            for (const auto &path : assets.getSources()) {
                if (path.extension() != ".prefab" || !accept(6, path)) {
                    continue;
                }
                ImGui::PushID(path.generic_string().c_str());
                const bool clicked = assetItem(path, "Prefab", IM_COL32(145, 153, 255, 255));
                const bool insert = clicked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                if (insert || ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                    const auto full_path = project_root / "Content" / path;
                    if (!preview || preview->path != full_path || insert) {
                        auto inspected = inspectPrefab(document->getScene().getWorld(), full_path);
                        preview = inspected ? std::optional{std::move(*inspected)} : std::nullopt;
                    }
                    const auto &source = preview;
                    if (source && insert) {
                        document->execute(std::make_unique<InsertSubtreeCommand>(source->text, source->link.asset));
                    } else if (source) {
                        ImGui::BeginTooltip();
                        ImGui::TextUnformatted(source->name.c_str());
                        for (const auto &[id, component] : source->components) {
                            ImGui::TextUnformatted(component.type_name.c_str());
                        }
                        ImGui::TextDisabled("Double-click to instantiate");
                        ImGui::EndTooltip();
                    } else {
                        ImGui::SetTooltip("Cannot load prefab");
                    }
                }
                ImGui::PopID();
            }
        }
#endif
        const auto model_assets =
            scene_viewport ? scene_viewport->getModelAssets() : std::span<const SceneModelAsset>{};
        std::filesystem::path pending;
        for (const std::filesystem::path &scene : scenes) {
            if (!accept(1, scene))
                continue;
            ImGui::PushID(scene.string().c_str());
            const bool is_open = document && document->getPath().lexically_normal() == scene.lexically_normal();
            if (assetItem(scene, "Scene", IM_COL32(94, 192, 255, 255), is_open) &&
                ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !is_open) {
                pending = scene;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", scene.string().c_str());
            }
            ImGui::PopID();
        }
        if (!pending.empty()) {
            if (auto opened = requestOpenScene(pending); !opened) {
                log::error(k_log_category, "Open failed: {}", opened.error().message);
            }
        }
        if (!tilemaps.empty()) {
            for (const auto &path : tilemaps) {
                if (!accept(2, path))
                    continue;
                ImGui::PushID(path.string().c_str());
                if (assetItem(path, "Tile Map", IM_COL32(98, 216, 178, 255)) &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    tilemap_editor.open(path);
                }
                ImGui::SetItemTooltip("%s", path.string().c_str());
                ImGui::PopID();
            }
        }
        if (!tilesets.empty()) {
            for (const auto &path : tilesets) {
                if (!accept(3, path))
                    continue;
                ImGui::PushID(path.string().c_str());
                assetItem(path, "Tileset", IM_COL32(255, 183, 95, 255));
                ImGui::SetItemTooltip("%s", path.string().c_str());
                if (ImGui::BeginPopupContextItem("Tileset Actions")) {
                    if (ImGui::MenuItem("Create Tile Map")) {
                        tilemap_editor.create(path);
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
        }
        if (!atlases.empty()) {
            for (const auto &path : atlases) {
                if (!accept(4, path))
                    continue;
                ImGui::PushID(path.string().c_str());
                if (assetItem(path, "Atlas", IM_COL32(244, 146, 166, 255)) &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    atlas_editor.open(path);
                }
                ImGui::SetItemTooltip("%s", path.string().c_str());
                ImGui::PopID();
            }
        }
#if defined(STAR_EDITOR_MODEL_IMPORT)
        bool open_convex_bake = false;
#endif
        if (!model_assets.empty()) {
            const bool can_place = document && !document->isRecovering() && !play_document;
            for (const auto &asset : model_assets) {
                if (!accept(5, asset.source))
                    continue;
                const std::string label = asset.source.filename().string();
                ImGui::PushID(asset.guid.toString().c_str());
                if (assetItem(asset.source, "Model", IM_COL32(212, 160, 255, 255)) &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && can_place) {
                    MeshRenderer mesh;
                    mesh.mesh = asset.guid;
                    document->execute(
                        std::make_unique<CreateObjectCommand>(asset.source.stem().string(), mesh, math::Vec3{}));
                }
                if (can_place && ImGui::BeginDragDropSource()) {
                    ImGui::SetDragDropPayload(k_scene_model_payload, &asset.guid, sizeof(asset.guid));
                    ImGui::TextUnformatted(label.c_str());
                    ImGui::EndDragDropSource();
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", asset.source.string().c_str());
                }
#if defined(STAR_EDITOR_MODEL_IMPORT)
                if (asset_pipeline::isCoacdAvailable() && ImGui::BeginPopupContextItem("Model Actions")) {
                    if (ImGui::MenuItem("Bake Convex Collider")) {
                        convex_bake_asset = asset.guid;
                        convex_bake_name = asset.source.generic_string();
                        convex_bake_status.clear();
                        open_convex_bake = true;
                    }
                    ImGui::EndPopup();
                }
#endif
                ImGui::PopID();
            }
        }
#if defined(STAR_EDITOR_MODEL_IMPORT)
        drawConvexBake(open_convex_bake);
#endif
        if (!matches)
            ImGui::TextDisabled("No matching assets in Content/");
        ImGui::EndChild();
        ImGui::End();
    }

#if defined(STAR_EDITOR_PACKAGE)
    void drawPackage() {
        if (!show_package || !project) {
            return;
        }
        ImGui::SetNextWindowSize({640.0F, 230.0F}, ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Build and Package", &show_package)) {
            ImGui::BeginDisabled(project_build.isRunning());
            ImGui::InputText("Shipping build directory", &package_build_directory);
            ImGui::InputText("Output directory", &package_output);
            ImGui::InputText("Runtime search paths", &package_runtime_dirs);
            ImGui::InputText("License files (Name=path)", &package_license_files);
            const bool unsaved = document && document->isDirty();
            if (unsaved) {
                ImGui::TextWrapped("Save the scene before packaging.");
            }
            ImGui::BeginDisabled(package_build_directory.empty() || package_output.empty() || unsaved || play_document);
            if (ImGui::Button("Package Shipping")) {
                const auto resolve = [&](std::string_view text) {
                    return project->resolve(std::filesystem::path(
                        std::u8string_view(reinterpret_cast<const char8_t *>(text.data()), text.size())));
                };
                const auto started =
                    project_build.startPackage(project->getPath(), resolve(package_build_directory),
                                               resolve(package_output), package_runtime_dirs, package_license_files);
                package_running = started.has_value();
                package_status = started ? "Packaging..." : started.error();
            }
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            if (!package_status.empty()) {
                ImGui::TextWrapped("%s", package_status.c_str());
            }
        }
        ImGui::End();
    }
#endif

    void drawProjectSettings() {
        if (!show_project_settings || !project || !project_draft) {
            return;
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, {0.5F, 0.5F});
        ImGui::SetNextWindowSize({540.0F, 410.0F}, ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Project Settings", &show_project_settings)) {
            ImGui::TextWrapped("%s", project->getPath().string().c_str());
            auto &settings = *project_draft;
            if (!settings.engine_version.empty() && settings.engine_version != EditorProject::engineVersion()) {
                ImGui::TextWrapped("Project engine %s differs from editor %s. Back up the project and check "
                                   "module compatibility before changing the version.",
                                   settings.engine_version.c_str(), EditorProject::engineVersion().data());
                if (ImGui::Button("Use current engine version")) {
                    settings.engine_version = EditorProject::engineVersion();
                }
            }
            for (const auto &property : projectSettingsType().properties) {
                if (property.kind != reflect::PropertyKind::String) {
                    continue;
                }
                void *value = property.get_mutable(&settings);
                auto text = property.format_scalar(value);
                if (ImGui::InputText(property.name.data(), &text)) {
                    static_cast<void>(property.parse_scalar(text, value));
                }
            }
            ImGui::SeparatorText("Game Modules");
            const auto path_type = reflect::makeValueInfo<std::filesystem::path>();
            std::optional<std::size_t> remove;
            std::optional<std::size_t> move_up;
            for (std::size_t index = 0; index < settings.modules.size(); ++index) {
                auto &path = settings.modules[index];
                auto module = path_type.format_scalar(&path);
                ImGui::PushID(static_cast<int>(index));
                ImGui::SetNextItemWidth(-115.0F);
                if (ImGui::InputText("##module", &module)) {
                    static_cast<void>(path_type.parse_scalar(module, &path));
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(index == 0);
                if (ImGui::SmallButton("Up")) {
                    move_up = index;
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::SmallButton("Remove")) {
                    remove = index;
                }
                ImGui::PopID();
            }
            if (remove) {
                settings.modules.erase(settings.modules.begin() + static_cast<std::ptrdiff_t>(*remove));
            } else if (move_up) {
                std::swap(settings.modules[*move_up], settings.modules[*move_up - 1]);
            }
            if (ImGui::Button("Add Module")) {
                settings.modules.emplace_back();
            }
            ImGui::TextDisabled("Startup scene and module changes apply on restart.");
            if (ImGui::Button("Save Project")) {
                const auto saved = project->save(settings);
                if (saved) {
                    project_save_error.clear();
                    show_project_settings = false;
                    log::info(k_log_category, "Project saved to {}", project->getPath().string());
                } else {
                    project_save_error = saved.error().message;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                show_project_settings = false;
            }
            if (!project_save_error.empty()) {
                ImGui::TextWrapped("%s", project_save_error.c_str());
            }
        }
        ImGui::End();
    }

    void draw_console() {
        if (!show_console) {
            return;
        }
        ImGui::SetNextWindowSize(ImVec2(720.0F, 240.0F), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Console", &show_console, ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::End();
            return;
        }
        if (ImGui::Button("Clear")) {
            project_build.clearDiagnostics();
            std::scoped_lock lock(mutex);
            entries.clear();
        }
        ImGui::SameLine();
        ImGui::Checkbox("Auto-scroll", &auto_scroll);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160.0F);
        int level = static_cast<int>(minimum_level);
        const char *levels[] = {"Trace", "Debug", "Info", "Warning", "Error", "Fatal"};
        if (ImGui::Combo("Level", &level, levels, IM_ARRAYSIZE(levels))) {
            minimum_level = static_cast<LogLevel>(level);
        }
        ImGui::Separator();

        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##log-search", "Filter messages or categories...", &log_search);
        std::vector<ConsoleEntry> snapshot;
        {
            std::scoped_lock lock(mutex);
            snapshot.assign(entries.begin(), entries.end());
        }
        ImGui::BeginChild("ConsoleScroll", ImVec2(0.0F, 0.0F), false, ImGuiWindowFlags_HorizontalScrollbar);
        int row_id = 0;
        for (const ConsoleEntry &entry : snapshot) {
            if (entry.level < minimum_level ||
                (!matchesSearch(entry.category, log_search) && !matchesSearch(entry.message, log_search))) {
                continue;
            }
            ImGui::PushStyleColor(ImGuiCol_Text, level_color(entry.level));
            ImGui::TextUnformatted(entry.category.c_str());
            ImGui::SameLine();
            if (entry.category == "CMake") {
                ImGui::PushID(row_id++);
                project_build.drawSourceLink(entry.message);
                ImGui::PopID();
            }
            ImGui::TextUnformatted(entry.message.c_str());
            ImGui::PopStyleColor();
        }
        if (auto_scroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0F) {
            ImGui::SetScrollHereY(1.0F);
        }
        ImGui::EndChild();
        ImGui::End();
    }

    void draw_statistics(const EditorShellStatus &status) {
        if (!show_stats) {
            return;
        }
        ImGui::SetNextWindowSize(ImVec2(320.0F, 240.0F), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Statistics", &show_stats, ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::End();
            return;
        }
        ImGui::Text("Frame %.2f ms", static_cast<double>(status.frame_time_ms));
        ImGui::Text("FPS %.1f", static_cast<double>(status.fps));
        ImGui::Separator();
        ImGui::Text("Window %u x %u", status.width, status.height);
        ImGui::Text("ImGui draw calls %u", status.draw_calls);
        if (const auto *active = activeDocument()) {
            ImGui::Text("Objects %zu", active->getScene().getObjectCount());
        }
        if (!status.device_name.empty()) {
            ImGui::Separator();
            ImGui::TextWrapped("GPU %.*s", static_cast<int>(status.device_name.size()), status.device_name.data());
        }
        ImGui::Separator();
        ImGui::Text("Dear ImGui %s", ImGui::GetVersion());
        ImGui::Text("Renderer: star-rhi");
        ImGui::End();
    }

    void handleShortcuts() {
        if (!ImGui::GetIO().KeyCtrl || ImGui::GetIO().WantTextInput || confirm_transition || !document ||
            project_picker.isOpen()) {
            return;
        }
        auto *active = activeDocument();
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
            focus_content = true;
        if (canSave() && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
            saveDocument();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Z, false) && active->undo()) {
            rename_target = {};
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Y, false) && active->redo()) {
            rename_target = {};
        }
    }

    void draw_frame(const EditorShellStatus &status, double now) {
        if (now >= next_scan) {
            rescan_content();
            next_scan = now + 2.0;
        }
        pollBuild();
        handleShortcuts();
        ImGuiViewport *viewport = ImGui::GetMainViewport();
        drawMenuBar();
        drawToolbar(viewport);
        drawStatus(viewport, status);
        const ImGuiID dockspace_id = ImGui::DockSpaceOverViewport(0, viewport, ImGuiDockNodeFlags_PassthruCentralNode);
        if (!layout_initialized && !pending_layout) {
            for (auto &[id, ext] : extensions) {
                const auto *settings = ImGui::FindWindowSettingsByID(ImHashStr(id.c_str()));
                ext.visible = settings && settings->DockId != 0;
            }
            const auto *node = ImGui::DockBuilderGetNode(dockspace_id);
            if (!node || !node->IsSplitNode())
                buildLayout(dockspace_id, *LayoutParser(studioLayout).parse());
        }
        layout_initialized = true;
        if (pending_layout) {
            buildLayout(dockspace_id, *pending_layout);
            pending_layout.reset();
        }
        tickPlay(status.frame_time_ms * 0.001F);
        draw_hierarchy();
        draw_inspector();
        if (scene_viewport && show_viewport) {
            if (ImGui::Begin("Scene", &show_viewport,
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse) &&
                activeDocument()) {
                scene_viewport->draw(*activeDocument(), status.frame_time_ms * 0.001F, play_document && !simulate);
            }
            ImGui::End();
        }
        if (std::exchange(focus_content, false)) {
            show_content = true;
            ImGui::SetNextWindowFocus();
        }
        drawContent();
        drawExtensions(status);
        tilemap_editor.draw();
        atlas_editor.draw();
        drawProjectSettings();
#if defined(STAR_EDITOR_PACKAGE)
        drawPackage();
#endif
        if (std::exchange(focus_console, false)) {
            show_console = true;
            ImGui::SetNextWindowFocus();
        }
        draw_console();
        project_build.drawSourcePreview();
        draw_statistics(status);
        drawUnsavedChanges();
        if (show_demo) {
            ImGui::ShowDemoWindow(&show_demo);
        }
    }
};

EditorShell::EditorShell() : m_impl(std::make_unique<Impl>()) {
    m_impl->sink = log::addSink(&Impl::on_log, m_impl.get());
    log::info(k_log_category, "Editor shell ready");
}

EditorShell::~EditorShell() {
    if (m_impl && m_impl->sink != 0) {
        log::removeSink(m_impl->sink);
    }
}

void PanelUi::heading(const char *label) { ImGui::SeparatorText(label); }
void PanelUi::text(const std::string &value) { ImGui::TextWrapped("%s", value.c_str()); }
bool PanelUi::button(const char *label) { return ImGui::Button(label); }
bool PanelUi::checkbox(const char *label, bool &value) { return ImGui::Checkbox(label, &value); }
bool PanelUi::input(const char *label, std::string &value) { return ImGui::InputText(label, &value); }

std::expected<void, UiError> EditorShell::registerPanel(std::string id, PanelDraw draw) {
    if (id.find_first_not_of(' ') == std::string::npos || id == "Open Project" || id == "Project Settings" ||
        id == "New C++ Project" || id == "Add C++ Type" || id == "Tile Map" || id == "Sprite Atlas" ||
        id == "Build and Package" || id == "Dear ImGui Demo" || m_impl->drawing || !draw || id.empty() ||
        id.size() > 80 || id.find_first_of("#<>\"\r\n\t") != std::string::npos || id.contains('\0') ||
        m_impl->panelFlags().contains(id))
        return std::unexpected(UiError{"Invalid or duplicate panel"});
    m_impl->extensions.emplace(std::move(id), Impl::Extension{std::move(draw)});
    return {};
}

bool EditorShell::unregisterPanel(std::string_view id) {
    if (m_impl->drawing || !m_impl->extensions.erase(std::string(id)))
        return false;
    if (m_impl->pending_layout && m_impl->pending_layout->contains(id))
        m_impl->pending_layout.reset();
    return true;
}

std::expected<void, UiError> EditorShell::applyLayout(std::string_view markup) {
    if (!m_impl->scheduleLayout(markup))
        return std::unexpected(UiError{m_impl->layout_error});
    return {};
}

void EditorShell::setLayoutFile(std::filesystem::path path) {
    m_impl->layout_file = std::move(path);
    if (!m_impl->layout_file.empty())
        m_impl->reloadLayout();
}

void EditorShell::setDocument(std::shared_ptr<EditorDocument> document) {
    m_impl->document = std::move(document);
    m_impl->rename_target = {};
}

std::shared_ptr<EditorDocument> EditorShell::getDocument() const { return m_impl ? m_impl->document : nullptr; }

std::expected<void, UiError> EditorShell::requestOpenScene(const std::filesystem::path &path) {
    if (m_impl->drawing) {
        return std::unexpected(UiError{"Cannot replace the scene during a panel draw"});
    }
    return m_impl->requestOpenScene(path);
}

void EditorShell::setProjectRoot(std::filesystem::path root) {
    m_impl->project_build.clearDiagnostics();
    m_impl->project_root = std::move(root);
#if defined(STAR_WITH_PROJECT_COOK)
    m_impl->selected_asset = {};
    m_impl->asset_report.clear();
    m_impl->move_destination.clear();
#endif
    if (m_impl->scene_viewport) {
        m_impl->scene_viewport->setProjectRoot(m_impl->project_root);
    }
    m_impl->next_scan = 0.0;
}

void EditorShell::setProject(std::shared_ptr<EditorProject> project) {
    m_impl->project = std::move(project);
    m_impl->project_draft.reset();
    m_impl->show_project_settings = false;
    if (m_impl->project) {
        setProjectRoot(m_impl->project->getRoot());
        if (m_impl->project->hasVersionMismatch()) {
            m_impl->project_draft = m_impl->project->getSettings();
            m_impl->show_project_settings = true;
            log::warning(k_log_category, "Project engine {} differs from editor {}. Review Project Settings.",
                         m_impl->project_draft->engine_version, EditorProject::engineVersion());
        }
    }
}

const std::filesystem::path &EditorShell::getProjectRoot() const noexcept {
    static const std::filesystem::path empty;
    return m_impl ? m_impl->project_root : empty;
}

void EditorShell::enableProjectHistory(std::filesystem::path file) {
    m_impl->project_picker.enableHistory(std::move(file));
    if (m_impl->project && m_impl->document &&
        (m_impl->project->getSettings().startup_scene.empty() || !m_impl->document->getPath().empty())) {
        m_impl->project_picker.remember(m_impl->project->getPath());
    }
}

std::span<const std::filesystem::path> EditorShell::getRecentProjects() const noexcept {
    return m_impl->project_picker.recent();
}

std::expected<void, UiError> EditorShell::openProject(const std::filesystem::path &path, bool trust_modules) try {
    auto &state = *m_impl;
    if (state.drawing) {
        return std::unexpected(UiError{"Cannot switch projects during a panel draw"});
    }
    if (const auto *blocker = state.projectSwitchBlocker()) {
        return std::unexpected(UiError{blocker});
    }
    if (path.extension() != ".starproject" || path.native().contains(std::filesystem::path::value_type{})) {
        return std::unexpected(UiError{"Select a .starproject file"});
    }
    auto project = EditorProject::open(std::filesystem::absolute(path).lexically_normal());
    if (!project) {
        return std::unexpected(UiError{std::move(project.error().message)});
    }
    const auto &settings = (*project)->getSettings();
    if (!settings.modules.empty() && !trust_modules) {
        return std::unexpected(
            UiError{"This project loads native C++ code. Allow modules only if you trust the project."});
    }
    std::vector<std::filesystem::path> modules;
    for (const auto &module : settings.modules) {
        modules.push_back((*project)->resolve(module));
    }
    const auto scene = (*project)->resolve(settings.startup_scene);
    auto opened = scene.empty() ? EditorDocument::createEmptyWithModules("Untitled", modules)
                                : EditorDocument::openWithModules(scene, modules);
    if (!opened) {
        return std::unexpected(UiError{std::move(opened.error().message)});
    }
    if (const auto objects = (*opened)->getScene().getObjects(); !objects.empty()) {
        if (const auto *first = (*opened)->getScene().findObject(objects.front())) {
            (*opened)->select(first->getGuid(), false);
        }
    }

    // Commit only after loading the startup scene and all its modules succeeded.
    state.tilemap_editor = {};
    state.atlas_editor = {};
    state.reload_status.clear();
    state.project_save_error.clear();
    state.content_search.clear();
    state.hierarchy_search.clear();
    state.asset_type = 0;
#if defined(STAR_EDITOR_PACKAGE)
    state.show_package = false;
    state.package_build_directory.clear();
    state.package_output = "Build/Release";
    state.package_runtime_dirs.clear();
    state.package_license_files.clear();
    state.package_status.clear();
#endif
    setProject(std::move(*project));
    setDocument(std::move(*opened));
    state.project_picker.remember(state.project->getPath());
    return {};
} catch (const std::system_error &error) {
    return std::unexpected(UiError{error.what()});
}

void EditorShell::draw(const EditorShellStatus &status) {
    m_impl->pollNative(*this);
    if (auto request = m_impl->project_picker.draw(*this)) {
        m_impl->startNative(std::move(*request));
    }
    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
    ImGuizmo::BeginFrame();
    m_impl->drawing = true;
    m_impl->draw_frame(status, ImGui::GetTime());
    m_impl->drawing = false;
}

std::expected<void, UiError> EditorShell::initializeViewport(rhi::Device &device, ImGuiLayer &layer,
                                                             const std::filesystem::path &shader_directory) {
    auto viewport = std::make_unique<SceneViewport>(device, layer);
    if (auto initialized = viewport->initialize(shader_directory); !initialized) {
        return std::unexpected(std::move(initialized.error()));
    }
    viewport->setProjectRoot(m_impl->project_root);
    m_impl->scene_viewport = std::move(viewport);
    return {};
}

void EditorShell::renderViewport(rhi::CommandList &commands) {
    if (m_impl->scene_viewport) {
        m_impl->scene_viewport->render(commands);
    }
}

EditorViewportTargets EditorShell::getViewportTargets() const noexcept {
    return m_impl->scene_viewport ? m_impl->scene_viewport->getTargets() : EditorViewportTargets{};
}

bool EditorShell::shouldQuit() const noexcept { return !m_impl || m_impl->quit; }

void EditorShell::requestQuit() {
    if (m_impl) {
        m_impl->requestQuit();
    }
}

} // namespace star::editor
