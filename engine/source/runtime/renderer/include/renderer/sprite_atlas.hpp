#pragma once

#include "asset/sprite_atlas_asset.hpp"
#include "renderer/sprite_mesh.hpp"

#include <array>
#include <cstdint>
#include <expected>

namespace star::renderer {

// UV of a region inside its page. Region pixels use the same top-left origin as the texture
// importer, so the returned rectangle matches `atlasRegion` for the same pixel rectangle.
[[nodiscard]] STAR_RENDERER_API std::expected<UvRect, SpriteError> regionUv(const SpriteAtlasAsset &atlas,
                                                                            const SpriteRegion &region);

// Authored pixel size of a region converted to world units.
[[nodiscard]] STAR_RENDERER_API std::expected<math::Vec2, SpriteError> regionSize(const SpriteRegion &region,
                                                                                  float pixels_per_unit);

// Nine slice margins in world units, ordered left, bottom, right, top.
[[nodiscard]] STAR_RENDERER_API std::array<float, 4> nineSliceMargins(const SpriteRegion &region,
                                                                      float pixels_per_unit);

struct SpritePlacement {
    // Pivot position in world units.
    math::Vec2 origin;
    // World size. Leave both axes at zero to derive it from the region pixels.
    math::Vec2 size;
    float pixels_per_unit = 1.0F;
    std::array<float, 4> tint{1.0F, 1.0F, 1.0F, 1.0F};
    std::int32_t layer = 0;
    std::int32_t order = 0;
};

// Builds a sprite for one region with its pivot at `placement.origin`. `SpriteStyle::texture` and
// `material` stay zero; the caller binds the page texture before uploading the mesh.
[[nodiscard]] STAR_RENDERER_API std::expected<Sprite, SpriteError>
spriteFromRegion(const SpriteAtlasAsset &atlas, const SpriteRegion &region, const SpritePlacement &placement);

} // namespace star::renderer
