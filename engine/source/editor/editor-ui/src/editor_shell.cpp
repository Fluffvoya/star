#include "editor-ui/editor_shell.hpp"

#include "core/log.hpp"
#include "editor/command.hpp"
#include "project_build.hpp"
#include "scene/world.hpp"
#include "scene_viewport.hpp"
#include "sprite_atlas_editor.hpp"
#include "tilemap_editor.hpp"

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
    bool reset_layout = false;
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
        const auto started =
            project_build.start(project->resolve(settings.build_directory), settings.build_configuration);
        if (!started) {
            reload_status = started.error();
            log::error(k_log_category, "Build could not start: {}", reload_status);
        } else {
            reload_status.clear();
        }
    }

    void pollBuild() {
        const auto status = project_build.poll();
        if (!status) {
            return;
        }
#if defined(STAR_EDITOR_PACKAGE)
        if (std::exchange(package_running, false)) {
            package_status = *status == 0 ? "Package created" : std::format("Packaging failed with exit code {}", *status);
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
        if (ImGui::BeginMenu("File")) {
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
            if (ImGui::MenuItem("Reset Layout")) {
                reset_layout = true;
            }
            ImGui::MenuItem("ImGui Demo", nullptr, &show_demo);
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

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
            ImGui::SameLine(0.0F, 20.0F);

            ImGui::BeginDisabled(!canSave());
            ImGui::PushStyleColor(ImGuiCol_Button, {0.16F, 0.38F, 0.55F, 1.0F});
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.20F, 0.46F, 0.65F, 1.0F});
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.14F, 0.31F, 0.46F, 1.0F});
            if (ImGui::Button("Play")) {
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

    void build_default_layout(ImGuiID dockspace_id) {
        ImGui::DockBuilderRemoveNode(dockspace_id);
        ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace_id, ImGui::GetMainViewport()->WorkSize);

        ImGuiID center = dockspace_id;
        ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.26F, nullptr, &center);
        ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.23F, nullptr, &center);
        ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.27F, nullptr, &center);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Content", bottom);
        ImGui::DockBuilderDockWindow("Console", bottom);
        ImGui::DockBuilderDockWindow("Statistics", bottom);
        ImGui::DockBuilderDockWindow("Scene", center);
        ImGui::DockBuilderFinish(dockspace_id);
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
            if (ImGui::Button("Create Object")) {
                active->execute(std::make_unique<CreateObjectCommand>("Object"));
            }
            ImGui::SameLine();
            const bool has_selection = active->findSelected() != nullptr;
            ImGui::BeginDisabled(!has_selection);
            if (ImGui::Button("Delete")) {
                const Guid target = active->getSelection().front();
                active->execute(std::make_unique<DeleteObjectCommand>(target));
                rename_target = {};
            }
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            ImGui::Separator();
            Scene &scene = active->getScene();
            std::map<Guid, std::vector<const GameObject *>> children;
            for (const ObjectHandle handle : scene.getObjects()) {
                if (const auto *object = scene.findObject(handle)) {
                    const auto *parent = object->getParent();
                    children[parent ? parent->getGuid() : Guid{}].push_back(object);
                }
            }
            if (children.empty()) {
                ImGui::TextDisabled("No objects in this scene");
            } else {
                drawHierarchyChildren(*active, children, {});
            }
        } else {
            ImGui::TextDisabled("No scene open");
        }
        ImGui::End();
    }

    void drawHierarchyChildren(EditorDocument &active, const std::map<Guid, std::vector<const GameObject *>> &children,
                               const Guid &parent) {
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
            if (expanded) {
                drawHierarchyChildren(active, children, guid);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }

    void push_property_command(EditorDocument &target, const Guid &object, reflect::TypeId component,
                               const std::vector<std::string> &path, std::string text) {
        target.execute(std::make_unique<SetPropertyCommand>(object, component, path, std::move(text)));
    }

    void draw_properties(EditorDocument &target, const Guid &object, reflect::TypeId component,
                         const reflect::TypeInfo &type, void *value, std::vector<std::string> &path) {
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
                    push_property_command(target, object, component, path, current ? "true" : "false");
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
                drawPropertyLabel(name);
                if (property.kind == reflect::PropertyKind::String ||
                    reflect::hasFlag(property.flags, reflect::PropertyFlags::ReadOnly) || !property.parse_scalar) {
                    ImGui::TextDisabled("%s", current.c_str());
                    ImGui::SetItemTooltip("%s", current.c_str());
                    break;
                }
                char input[128]{};
                current.copy(input, sizeof(input) - 1);
                ImGui::PushID(name.c_str());
                ImGui::SetNextItemWidth(-1.0F);
                if (ImGui::InputText("##value", input, sizeof(input), ImGuiInputTextFlags_EnterReturnsTrue) &&
                    current != input) {
                    push_property_command(target, object, component, path, input);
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
                                    push_property_command(target, object, component, path, std::string(entry.name));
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
                        draw_properties(target, object, component, *nested, member, path);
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
            ImGui::TextDisabled("Select an object in the hierarchy");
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
        }
        ImGui::EndDisabled();
        ImGui::TextDisabled("Object ID %.8s", selection_id.c_str());
        ImGui::SetItemTooltip("%s", selection_id.c_str());
        if (play_document && document->getScene().findObject(selected->getGuid()) && ImGui::Button("Keep Transform")) {
            document->execute(std::make_unique<SetTransformCommand>(selected->getGuid(), selected->getTransform()));
        }

        Scene &scene = active->getScene();
        const ObjectHandle handle = selected->getHandle();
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
                if (ImGui::CollapsingHeader(componentLabel(*type).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                    std::vector<std::string> path;
                    draw_properties(*active, object, component, *type, value, path);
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
        if (pending_component && !active->isRecovering()) {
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

    void draw_content(bool focus) {
        if (!show_content) {
            return;
        }
        if (focus) {
            ImGui::SetNextWindowFocus();
        }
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
        ImGui::TextDisabled("Content/");
        ImGui::SetItemTooltip("%s", (project_root / "Content").string().c_str());
        ImGui::Separator();
        const auto model_assets =
            scene_viewport ? scene_viewport->getModelAssets() : std::span<const SceneModelAsset>{};
        if (scenes.empty() && model_assets.empty() && tilemaps.empty() && tilesets.empty() && atlases.empty()) {
            ImGui::TextDisabled("No supported assets under Content/");
        } else if (!scenes.empty()) {
            ImGui::SeparatorText("Scenes");
        }
        std::shared_ptr<EditorDocument> pending;
        for (const std::filesystem::path &scene : scenes) {
            const std::string label = scene.filename().string();
            ImGui::PushID(scene.string().c_str());
            const bool is_open = document && document->getPath().lexically_normal() == scene.lexically_normal();
            if (ImGui::Selectable(label.c_str(), is_open, ImGuiSelectableFlags_AllowDoubleClick) &&
                ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !is_open) {
                if (auto opened = document ? document->openScene(scene) : EditorDocument::open(scene); opened) {
                    pending = *opened;
                } else {
                    log::error(k_log_category, "Open failed: {}", opened.error().message);
                }
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", scene.string().c_str());
            }
            ImGui::PopID();
        }
        if (pending) {
            requestTransition(std::move(pending));
        }
        if (!tilemaps.empty()) {
            ImGui::SeparatorText("Tile Maps");
            for (const auto &path : tilemaps) {
                ImGui::PushID(path.string().c_str());
                if (ImGui::Selectable(path.filename().string().c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    tilemap_editor.open(path);
                }
                ImGui::SetItemTooltip("%s", path.string().c_str());
                ImGui::PopID();
            }
        }
        if (!tilesets.empty()) {
            ImGui::SeparatorText("Tilesets");
            for (const auto &path : tilesets) {
                ImGui::PushID(path.string().c_str());
                ImGui::Selectable(path.filename().string().c_str());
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
            ImGui::SeparatorText("Sprite Atlases");
            for (const auto &path : atlases) {
                ImGui::PushID(path.string().c_str());
                if (ImGui::Selectable(path.filename().string().c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) &&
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
            ImGui::SeparatorText("Models");
            const bool can_place = document && !document->isRecovering() && !play_document;
            for (const auto &asset : model_assets) {
                const std::string label = asset.source.filename().string();
                ImGui::PushID(asset.guid.toString().c_str());
                if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) &&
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
            ImGui::BeginDisabled(package_build_directory.empty() || package_output.empty());
            if (ImGui::Button("Package Shipping")) {
                const auto resolve = [&](std::string_view text) {
                    return project->resolve(std::filesystem::path(
                        std::u8string_view(reinterpret_cast<const char8_t *>(text.data()), text.size())));
                };
                const auto started = project_build.startPackage(project->getPath(), resolve(package_build_directory),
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

        std::vector<ConsoleEntry> snapshot;
        {
            std::scoped_lock lock(mutex);
            snapshot.assign(entries.begin(), entries.end());
        }
        ImGui::BeginChild("ConsoleScroll", ImVec2(0.0F, 0.0F), false, ImGuiWindowFlags_HorizontalScrollbar);
        for (const ConsoleEntry &entry : snapshot) {
            if (entry.level < minimum_level) {
                continue;
            }
            ImGui::PushStyleColor(ImGuiCol_Text, level_color(entry.level));
            ImGui::TextUnformatted(entry.category.c_str());
            ImGui::SameLine();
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
        if (!ImGui::GetIO().KeyCtrl || ImGui::GetIO().WantTextInput || confirm_transition || !document) {
            return;
        }
        auto *active = activeDocument();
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
        const ImGuiID dockspace_id = ImGui::DockSpaceOverViewport(0, viewport, ImGuiDockNodeFlags_PassthruCentralNode);
        bool focus_content = false;
        if (reset_layout || !layout_initialized) {
            const auto *node = ImGui::DockBuilderGetNode(dockspace_id);
            if (reset_layout || node == nullptr || !node->IsSplitNode()) {
                show_hierarchy = show_inspector = show_viewport = show_content = show_console = show_stats = true;
                build_default_layout(dockspace_id);
                focus_content = true;
            }
            layout_initialized = true;
            reset_layout = false;
        }
        tickPlay(status.frame_time_ms * 0.001F);
        draw_hierarchy();
        draw_inspector();
        if (scene_viewport && show_viewport) {
            if (const auto *center = ImGui::DockBuilderGetCentralNode(dockspace_id)) {
                ImGui::SetNextWindowDockID(center->ID, ImGuiCond_FirstUseEver);
            }
            if (ImGui::Begin("Scene", &show_viewport,
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse) &&
                activeDocument()) {
                scene_viewport->draw(*activeDocument(), status.frame_time_ms * 0.001F, play_document && !simulate);
            }
            ImGui::End();
        }
        draw_content(focus_content);
        tilemap_editor.draw();
        atlas_editor.draw();
        drawProjectSettings();
#if defined(STAR_EDITOR_PACKAGE)
        drawPackage();
#endif
        draw_console();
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

void EditorShell::setDocument(std::shared_ptr<EditorDocument> document) {
    m_impl->document = std::move(document);
    m_impl->rename_target = {};
}

std::shared_ptr<EditorDocument> EditorShell::getDocument() const { return m_impl ? m_impl->document : nullptr; }

void EditorShell::setProjectRoot(std::filesystem::path root) {
    m_impl->project_root = std::move(root);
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

void EditorShell::draw(const EditorShellStatus &status) {
    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
    ImGuizmo::BeginFrame();
    m_impl->draw_frame(status, ImGui::GetTime());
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

bool EditorShell::shouldQuit() const noexcept { return !m_impl || m_impl->quit; }

void EditorShell::requestQuit() {
    if (m_impl) {
        m_impl->requestQuit();
    }
}

} // namespace star::editor
