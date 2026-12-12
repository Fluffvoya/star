#pragma once

#include "asset-pipeline/asset_database.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace star::asset_pipeline {

struct CookReference {
    Guid target;
    Guid object;
    std::string type;
    std::string field;
    bool required = true;
    std::string expected_type{};
};

enum class CookPlanErrorCode : std::uint8_t {
    MissingStartupScene,
    MissingRequiredAsset,
    InvalidRuntimeData,
    MissingScanner,
    AllocationFailed,
    InvalidContentDatabase,
};

struct CookPlanError {
    CookPlanErrorCode code;
    std::filesystem::path source;
    Guid asset;
    Guid object;
    std::string type;
    std::string field;
    Guid target;
};

struct CookAsset {
    AssetLocation location;
    std::vector<Guid> dependencies;
};

struct CookPlan {
    Guid startup_scene;
    std::map<Guid, CookAsset> reachable;
    std::vector<Guid> unreferenced;
};

// A scanner validates the authored asset and reports its direct references. It runs synchronously
// once per reachable GUID, and must keep the database snapshot unchanged while planning.
using CookDependencyScanner = std::function<std::expected<std::vector<CookReference>, CookPlanError>(
    Guid, const AssetLocation &, const AssetMeta &)>;

// startup_scene is relative to the content root. Reachable assets and dependency GUIDs are ordered by GUID.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<CookPlan, CookPlanError>
planCook(const AssetDatabase &database, const std::filesystem::path &startup_scene, std::span<const Guid> always_cook,
         const CookDependencyScanner &scan_dependencies);

} // namespace star::asset_pipeline
