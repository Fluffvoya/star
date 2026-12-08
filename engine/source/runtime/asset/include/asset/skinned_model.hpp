#pragma once

#include "asset/model_asset.hpp"

namespace star {

struct SkinJoint {
    std::uint16_t joint = 0;
    math::Mat4 inverse_bind = math::Mat4::identity();
};

struct SkinWeights {
    std::array<std::uint8_t, 4> indices{};
    std::array<std::uint8_t, 4> weights{};
};

struct SkinnedModelAsset {
    StaticModelAsset geometry;
    std::vector<SkinJoint> palette;
    // One skin weight per vertex, grouped in the same order as geometry.parts.
    std::vector<std::vector<SkinWeights>> influences;
};

enum class SkinError { InvalidModel, InvalidPose, InvalidArchive, AllocationFailed };

[[nodiscard]] STAR_ASSET_API std::expected<std::vector<std::byte>, SkinError>
writeSkinnedModel(const SkinnedModelAsset &model);
[[nodiscard]] STAR_ASSET_API std::expected<SkinnedModelAsset, SkinError>
readSkinnedModel(std::span<const std::byte> bytes);

// Deforms one part using model-space joint matrices. The original index buffer and materials can be reused.
[[nodiscard]] STAR_ASSET_API std::expected<std::vector<StaticMeshVertex>, SkinError>
skinVertices(const SkinnedModelAsset &model, std::size_t part, std::span<const math::Mat4> pose);

} // namespace star
