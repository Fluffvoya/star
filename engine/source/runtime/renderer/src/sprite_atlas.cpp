#include "renderer/sprite_atlas.hpp"

#include <cmath>

namespace star::renderer {

std::expected<UvRect, SpriteError> regionUv(const SpriteAtlasAsset &atlas, const SpriteRegion &region) {
    if (region.page >= atlas.pages.size()) {
        return std::unexpected(SpriteError::InvalidInput);
    }
    const auto &page = atlas.pages[region.page];
    const PixelRect rectangle{region.rect[0], region.rect[1], region.rect[2], region.rect[3]};
    return atlasRegion(page.width, page.height, rectangle);
}

std::expected<math::Vec2, SpriteError> regionSize(const SpriteRegion &region, float pixels_per_unit) {
    if (!std::isfinite(pixels_per_unit) || pixels_per_unit <= 0.0F || region.rect[2] == 0 || region.rect[3] == 0) {
        return std::unexpected(SpriteError::InvalidInput);
    }
    return math::Vec2{static_cast<float>(region.rect[2]) / pixels_per_unit,
                      static_cast<float>(region.rect[3]) / pixels_per_unit};
}

std::array<float, 4> nineSliceMargins(const SpriteRegion &region, float pixels_per_unit) {
    if (!std::isfinite(pixels_per_unit) || pixels_per_unit <= 0.0F) {
        return {};
    }
    std::array<float, 4> margins{};
    for (std::size_t index = 0; index < margins.size(); ++index) {
        margins[index] = static_cast<float>(region.border[index]) / pixels_per_unit;
    }
    return margins;
}

std::expected<Sprite, SpriteError> spriteFromRegion(const SpriteAtlasAsset &atlas, const SpriteRegion &region,
                                                    const SpritePlacement &placement) {
    const auto uv = regionUv(atlas, region);
    if (!uv) {
        return std::unexpected(uv.error());
    }
    math::Vec2 size = placement.size;
    if (size.x <= 0.0F || size.y <= 0.0F) {
        const auto derived = regionSize(region, placement.pixels_per_unit);
        if (!derived) {
            return std::unexpected(derived.error());
        }
        size = *derived;
    }
    // The pivot is measured from the corner that receives `uv.minimum`.
    Sprite sprite;
    sprite.position = {placement.origin.x - region.pivot[0] * size.x, placement.origin.y - region.pivot[1] * size.y};
    sprite.size = size;
    sprite.style.uv = *uv;
    sprite.style.tint = placement.tint;
    sprite.layer = placement.layer;
    sprite.order = placement.order;
    return sprite;
}

} // namespace star::renderer
