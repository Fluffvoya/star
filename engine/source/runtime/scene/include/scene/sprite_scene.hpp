#pragma once

#include "asset/sprite_atlas_asset.hpp"
#include "renderer/sprite_atlas.hpp"
#include "scene/export.hpp"
#include "scene/game_object.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace star {

class Scene;

enum class SpriteSceneErrorCode : std::uint8_t {
    QueryFailed,
    MissingAtlas,
    MissingRegion,
    InvalidRegion,
    MissingPageTexture,
    AllocationFailed,
};

struct SpriteSceneError {
    SpriteSceneErrorCode code;
    ObjectHandle object{};
    Guid atlas{};
    std::string region;
};

// An atlas loaded for extraction. Page textures hold one renderer texture id per page, in page order.
struct SpriteAtlasBinding {
    Guid atlas;
    const SpriteAtlasAsset *asset = nullptr;
    std::span<const std::uint32_t> page_textures;
};

// Extracts active SpriteRenderer2D components that name a region into renderer sprites. World positions are
// baked into the sprite positions, so the result feeds buildSpriteMesh directly. The region supplies
// the UVs, pivot and size; the component supplies the tint, layer and order. Sprites without a
// region keep the low level UV entry of buildSpriteScene in sprite_snapshot.hpp.
[[nodiscard]] STAR_SCENE_API std::expected<std::vector<renderer::Sprite>, SpriteSceneError>
buildAtlasSpriteScene(Scene &scene, std::span<const SpriteAtlasBinding> atlases);

} // namespace star
