#pragma once

#if defined(STAR_WITH_PROJECT_COOK)
#include "asset-pipeline/cook_plan.hpp"
#include "asset/shader_variants.hpp"
#include "editor/project.hpp"

namespace star::editor {

// The database and scanner use paths relative to the project's Content directory.
[[nodiscard]] STAR_EDITORCORE_API std::expected<asset_pipeline::CookPlan, asset_pipeline::CookPlanError>
planProjectCook(const EditorProject &project, const asset_pipeline::CookDependencyScanner &scan_dependencies);

enum class CookPlatform : std::uint8_t { Windows, Linux, MacOS };

struct CookedAsset {
    std::string type;
    std::vector<std::byte> bytes;
};

struct CookedProject {
    asset_pipeline::CookPlan plan;
    std::map<Guid, CookedAsset> assets;
    std::vector<MaterialVariantKey> shader_variants;
};

// Returns payloads only after the complete reachable graph has passed validation.
[[nodiscard]] STAR_EDITORCORE_API std::expected<CookedProject, asset_pipeline::CookPlanError>
cookProjectAssets(const EditorProject &project, CookPlatform platform);

} // namespace star::editor
#endif
