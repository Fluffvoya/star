#pragma once

#include "renderer/sprite_mesh.hpp"
#include "scene/export.hpp"
#include "scene/game_object.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <vector>

namespace star {

class Scene;

struct SpriteSceneEntry {
    // Atlas texture asset that owns the sprite. The consumer maps it to an uploaded page.
    Guid atlas;
    renderer::Sprite sprite;
};

// A renderer-owned snapshot of 2D drawables. Sprites are in world space and keep their layer and order.
struct SpriteScene {
    std::vector<SpriteSceneEntry> sprites;
    // True when at least one component asks for Y sorting within its layer and order.
    bool sort_by_y = false;
};

// Extracts direct-UV sprites and tilemaps. Use buildAtlasSpriteScene for sprites that name a region.
// Tilemaps resolve from content_directory as <guid>.tilemap plus the tileset named inside it.
// Pass an empty directory to skip tilemap components.
[[nodiscard]] STAR_SCENE_API std::expected<SpriteScene, SceneError>
buildSpriteScene(const Scene &scene, const std::filesystem::path &content_directory = {});

} // namespace star
