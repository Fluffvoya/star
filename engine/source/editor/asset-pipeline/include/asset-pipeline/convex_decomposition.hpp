#pragma once

#include "asset-pipeline/derived_data_cache.hpp"
#include "asset/model_asset.hpp"
#include "core/math.hpp"

#include <cstdint>
#include <string>

namespace star::asset_pipeline {

struct ConvexMeshView {
    std::span<const math::Vec3> vertices;
    std::span<const std::uint32_t> indices;
};

struct ConvexHullMesh {
    std::vector<math::Vec3> vertices;
    std::vector<std::uint32_t> indices;
};

struct ConvexDecompositionSettings {
    float concavity = 0.05F;
    std::uint32_t max_hulls = 16;
    std::uint32_t max_vertices_per_hull = 64;
    std::uint32_t samples = 2000;
    std::uint32_t search_nodes = 20;
    std::uint32_t search_iterations = 150;
    std::uint32_t search_depth = 3;
    std::uint32_t seed = 0;
};

enum class ConvexDecompositionErrorCode : std::uint8_t {
    InvalidMesh,
    InvalidSettings,
    BackendUnavailable,
    BackendFailure,
    CacheIo,
};

struct ConvexDecompositionError {
    ConvexDecompositionErrorCode code;
    std::string message;
};

struct ConvexDecompositionResult {
    std::vector<ConvexHullMesh> hulls;
    DerivedDataKey key;
    bool cache_hit = false;
};

class STAR_ASSETPIPELINE_API ConvexDecompositionBackend {
  public:
    virtual ~ConvexDecompositionBackend();
    // Change the identity when backend behavior or the bundled version changes.
    [[nodiscard]] virtual std::string_view cacheIdentity() const noexcept = 0;
    [[nodiscard]] virtual std::expected<std::vector<ConvexHullMesh>, ConvexDecompositionError>
    run(ConvexMeshView mesh, const ConvexDecompositionSettings &settings) const = 0;
};

[[nodiscard]] STAR_ASSETPIPELINE_API bool isCoacdAvailable() noexcept;

// Runs the default backend on a closed, consistently wound indexed triangle mesh.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<ConvexDecompositionResult, ConvexDecompositionError>
decomposeConvex(ConvexMeshView mesh, const ConvexDecompositionSettings &settings = {},
                const DerivedDataCache *cache = nullptr);

[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<ConvexDecompositionResult, ConvexDecompositionError>
decomposeConvex(ConvexMeshView mesh, const ConvexDecompositionSettings &settings,
                const ConvexDecompositionBackend &backend, const DerivedDataCache *cache = nullptr);

// Welds coincident positions at render seams before validating the closed mesh.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<ConvexDecompositionResult, ConvexDecompositionError>
decomposeModelConvex(const StaticModelAsset &model, const ConvexDecompositionSettings &settings,
                     const DerivedDataCache *cache = nullptr);

// Uses the SMDL container with one model part per convex hull.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<std::vector<std::byte>, ModelAssetError>
writeConvexModel(std::span<const ConvexHullMesh> hulls);

} // namespace star::asset_pipeline
