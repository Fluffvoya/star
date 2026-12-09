#pragma once

#if defined(STAR_WITH_PROJECT_COOK)
#include "asset-pipeline/cook_plan.hpp"
#include "editor/project.hpp"

namespace star::editor {

// The database and scanner use paths relative to the project's Content directory.
[[nodiscard]] STAR_EDITORCORE_API std::expected<asset_pipeline::CookPlan, asset_pipeline::CookPlanError>
planProjectCook(const EditorProject &project, const asset_pipeline::CookDependencyScanner &scan_dependencies);

} // namespace star::editor
#endif
