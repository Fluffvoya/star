#pragma once

#include "asset-pipeline/model_importer.hpp"
#include "asset-pipeline/skeletal_cook.hpp"
#include "asset/skinned_model.hpp"

namespace star::asset_pipeline {

struct ImportedSkinnedModel {
    SkinnedModelAsset model;
    CookedSkeletalAnimation animation;
    // Parallel to animation.clips.
    std::vector<std::string> clip_names;
};

// Selects a skinned mesh node in source file order. Geometry stays in bind coordinates and
// the joint pose supplied to skinVertices produces model-space vertices.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<ImportedSkinnedModel, ModelImportError>
importGltfSkinnedModel(std::span<const std::byte> source, const GltfBufferResolver &resolver = {},
                       std::size_t skinned_mesh = 0);

[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<ImportedSkinnedModel, ModelImportError>
importFbxSkinnedModel(std::span<const std::byte> source, std::size_t skinned_mesh = 0);

} // namespace star::asset_pipeline
