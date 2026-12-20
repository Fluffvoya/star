#include "editor/project_cook.hpp"

#include "scene/scene_archive.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <new>
#include <utility>

namespace star::editor {

std::expected<asset_pipeline::CookPlan, asset_pipeline::CookPlanError>
planProjectCook(const EditorProject &project, const asset_pipeline::CookDependencyScanner &scan_dependencies) try {
    using namespace asset_pipeline;
    const auto &settings = project.getSettings();
    const auto content = (project.getRoot() / "Content").lexically_normal();
    const auto startup = project.resolve(settings.startup_scene).lexically_relative(content);
    if (settings.startup_scene.empty() || startup.empty() || *startup.begin() == "..") {
        return std::unexpected(CookPlanError{
            CookPlanErrorCode::MissingStartupScene, project.getPath(), {}, {}, "ProjectSettings", "/StartupScene", {}});
    }

    AssetDatabase database;
    if (auto scanned = database.scan(content); !scanned) {
        return std::unexpected(CookPlanError{CookPlanErrorCode::InvalidContentDatabase,
                                             std::move(scanned.error().path),
                                             {},
                                             {},
                                             "AssetMeta",
                                             std::move(scanned.error().field),
                                             {}});
    }
    auto plan = planCook(database, startup, settings.always_cook, scan_dependencies);
    if (!plan) {
        auto &source = plan.error().source;
        source = source.empty() ? project.getPath() : content / source;
    }
    return plan;
} catch (const std::bad_alloc &) {
    return std::unexpected(
        asset_pipeline::CookPlanError{asset_pipeline::CookPlanErrorCode::AllocationFailed, {}, {}, {}, {}, {}, {}});
}

namespace {
namespace fs = std::filesystem;

auto assetError(std::string message) {
    return std::unexpected(EditorError{EditorErrorCode::InvalidProject, std::move(message)});
}

fs::path sidecar(fs::path path) {
    path += ".meta";
    return path;
}
} // namespace

std::expected<void, EditorError> moveAsset(const EditorProject &project, Guid asset, const fs::path &destination) try {
    const auto content = fs::canonical(project.getRoot() / "Content");
    asset_pipeline::AssetDatabase database;
    if (!database.scan(content)) {
        return assetError("Cannot index Content");
    }
    const auto *location = database.findAsset(asset);
    if (!location || location->sub_asset_index || destination.has_root_path() || !destination.has_filename() ||
        destination.extension() != location->source.extension() ||
        destination.string().find(':') != std::string::npos) {
        return assetError("Choose a relative destination with the same extension");
    }
    const auto source = content / location->source;
    const auto target = content / destination;
    const auto relative = fs::canonical(target.parent_path()).lexically_relative(content);
    if (relative.empty() || *relative.begin() == ".." || fs::exists(fs::symlink_status(target)) ||
        fs::exists(fs::symlink_status(sidecar(target))) ||
        fs::equivalent(source, project.resolve(project.getSettings().startup_scene))) {
        return assetError("Destination occupied or outside Content, or source is the startup scene");
    }
    fs::rename(source, target);
    std::error_code error;
    fs::rename(sidecar(source), sidecar(target), error);
    if (error) {
        fs::rename(target, source);
        return assetError(error.message());
    }
    return {};
} catch (const fs::filesystem_error &error) {
    return assetError(error.what());
}

std::expected<std::vector<fs::path>, EditorError> findAssetReferences(const EditorProject &project, const Scene &scene,
                                                                      Guid asset) try {
    const auto content = project.getRoot() / "Content";
    asset_pipeline::AssetDatabase database;
    if (!database.scan(content)) {
        return assetError("Cannot index Content");
    }
    const auto *location = database.findAsset(asset);
    if (!location) {
        return assetError("Missing asset");
    }
    std::vector<std::string> ids{asset.toString()};
    for (const auto &sub : database.findMeta(location->source)->sub_assets) {
        ids.push_back(sub.guid.toString());
    }
    const auto matches = [&](std::string_view text) {
        return std::ranges::any_of(ids, [&](const auto &id) { return text.contains(id); });
    };
    auto current = saveSceneYaml(scene);
    if (!current) {
        return assetError("Could not check unsaved changes");
    }
    std::vector<fs::path> references;
    if (matches(*current)) {
        references.emplace_back("Active scene");
    }
    const auto source = content / location->source;
    if (project.resolve(project.getSettings().startup_scene).lexically_normal() == source.lexically_normal() ||
        std::ranges::any_of(project.getSettings().always_cook, [&](Guid id) { return matches(id.toString()); })) {
        references.push_back(project.getPath());
    }
    for (const auto &entry : fs::recursive_directory_iterator(content)) {
        if (!fs::is_regular_file(entry.symlink_status()) || entry.path() == source || entry.path() == sidecar(source)) {
            continue;
        }
        std::ifstream input(entry.path(), std::ios::binary);
        std::array<char, 65536> bytes;
        std::string chunk;
        do {
            input.read(bytes.data(), bytes.size());
            chunk.append(bytes.data(), static_cast<std::size_t>(input.gcount()));
            std::ranges::transform(chunk, chunk.begin(), [](char ch) {
                return ch >= 'A' && ch <= 'F' ? static_cast<char>(ch + 'a' - 'A') : ch;
            });
            if (matches(chunk)) {
                references.push_back(entry.path().lexically_relative(content));
                break;
            }
            if (chunk.size() >= 32) {
                chunk.erase(0, chunk.size() - 31);
            }
        } while (input);
        if (!input && !input.eof()) {
            return assetError("Cannot read " + entry.path().string());
        }
    }
    return references;
} catch (const fs::filesystem_error &error) {
    return assetError(error.what());
}

} // namespace star::editor
