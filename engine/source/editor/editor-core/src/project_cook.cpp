#include "editor/project_cook.hpp"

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

} // namespace star::editor
