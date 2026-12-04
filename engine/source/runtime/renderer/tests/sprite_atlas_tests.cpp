#include "test_support.hpp"

#include "renderer/sprite_atlas.hpp"

namespace {

star::SpriteAtlasAsset sampleAtlas() {
    using namespace star;
    SpriteAtlasAsset atlas;
    atlas.pages.push_back({"main", *Guid::parse("1234567890abcdef1234567890abcdef"), 256, 128});
    atlas.pages.push_back({"extra", *Guid::parse("0f1e2d3c4b5a69788796a5b4c3d2e1f0"), 64, 64});
    atlas.regions.push_back({"hero", {0, 0, 32, 48}, {0.5F, 0.0F}, {}, SpritePhysicsShape::Box, {16.0F, 24.0F}, 0});
    atlas.regions.push_back({"panel", {8, 8, 48, 32}, {0.5F, 0.5F}, {8, 4, 8, 4}, SpritePhysicsShape::None, {}, 1});
    return atlas;
}

STAR_TEST(spriteAtlasRegionsConvertToTheSameUvAsPixelRectangles) {
    const auto atlas = sampleAtlas();
    const auto hero = star::renderer::regionUv(atlas, atlas.regions[0]);
    STAR_CHECK(hero);
    const auto reference = star::renderer::atlasRegion(256, 128, {0, 0, 32, 48});
    STAR_CHECK(reference && hero->minimum.x == reference->minimum.x && hero->maximum.y == reference->maximum.y);
    STAR_CHECK(hero->minimum.x == 0.0F && hero->maximum.x == 32.0F / 256.0F);
    STAR_CHECK(hero->minimum.y == 0.0F && hero->maximum.y == 48.0F / 128.0F);

    const auto panel = star::renderer::regionUv(atlas, atlas.regions[1]);
    STAR_CHECK(panel);
    STAR_CHECK(panel->minimum.x == 8.0F / 64.0F && panel->maximum.y == 40.0F / 64.0F);

    auto broken = atlas.regions[0];
    broken.page = 5;
    STAR_CHECK(!star::renderer::regionUv(atlas, broken));
    broken = atlas.regions[0];
    broken.rect[2] = 300;
    STAR_CHECK(!star::renderer::regionUv(atlas, broken));
}

STAR_TEST(spriteAtlasRegionsConvertPixelsToWorldUnits) {
    const auto atlas = sampleAtlas();
    const auto size = star::renderer::regionSize(atlas.regions[0], 16.0F);
    STAR_CHECK(size && size->x == 2.0F && size->y == 3.0F);
    STAR_CHECK(!star::renderer::regionSize(atlas.regions[0], 0.0F));
    auto broken = atlas.regions[0];
    broken.rect[2] = 0;
    STAR_CHECK(!star::renderer::regionSize(broken, 16.0F));

    const auto margins = star::renderer::nineSliceMargins(atlas.regions[1], 16.0F);
    STAR_CHECK(margins[0] == 0.5F && margins[1] == 0.25F && margins[2] == 0.5F && margins[3] == 0.25F);
    const auto none = star::renderer::nineSliceMargins(atlas.regions[0], 16.0F);
    STAR_CHECK(none[0] == 0.0F && none[3] == 0.0F);
}

STAR_TEST(spriteFromRegionPlacesThePivotAtTheOrigin) {
    const auto atlas = sampleAtlas();
    star::renderer::SpritePlacement placement;
    placement.origin = {10.0F, 5.0F};
    placement.pixels_per_unit = 16.0F;
    placement.layer = 3;
    placement.order = 2;
    placement.tint = {1.0F, 0.5F, 0.25F, 0.75F};
    const auto hero = star::renderer::spriteFromRegion(atlas, atlas.regions[0], placement);
    STAR_CHECK(hero);
    // A bottom centre pivot keeps the origin on the bottom edge of the sprite.
    STAR_CHECK(hero->position.x == 9.0F && hero->position.y == 5.0F);
    STAR_CHECK(hero->size.x == 2.0F && hero->size.y == 3.0F);
    STAR_CHECK(hero->layer == 3 && hero->order == 2);
    STAR_CHECK(hero->style.tint[3] == 0.75F && hero->style.texture == 0);
    STAR_CHECK(hero->style.uv.maximum.x == 32.0F / 256.0F);

    // An explicit size overrides the authored pixels and moves the pivot accordingly.
    placement.size = {4.0F, 6.0F};
    const auto scaled = star::renderer::spriteFromRegion(atlas, atlas.regions[0], placement);
    STAR_CHECK(scaled && scaled->position.x == 8.0F && scaled->position.y == 5.0F);
    STAR_CHECK(scaled->size.x == 4.0F && scaled->size.y == 6.0F);

    const auto centred = star::renderer::spriteFromRegion(atlas, atlas.regions[1], placement);
    STAR_CHECK(centred && centred->position.x == 10.0F - 2.0F && centred->position.y == 5.0F - 3.0F);

    auto broken = atlas.regions[0];
    broken.page = 9;
    STAR_CHECK(!star::renderer::spriteFromRegion(atlas, broken, placement));
    placement.pixels_per_unit = 0.0F;
    placement.size = {};
    STAR_CHECK(!star::renderer::spriteFromRegion(atlas, atlas.regions[0], placement));
}

STAR_TEST(spriteFromRegionFeedsTheSpriteMeshBatch) {
    const auto atlas = sampleAtlas();
    star::renderer::SpritePlacement placement;
    placement.origin = {0.0F, 0.0F};
    placement.pixels_per_unit = 16.0F;
    const auto sprite = star::renderer::spriteFromRegion(atlas, atlas.regions[0], placement);
    STAR_CHECK(sprite);
    auto styled = *sprite;
    styled.style.texture = 4;
    const std::array sprites{styled};
    const auto mesh = star::renderer::buildSpriteMesh(sprites);
    STAR_CHECK(mesh && mesh->vertices.size() == 4 && mesh->indices.size() == 6);
    STAR_CHECK(mesh->draws.size() == 1 && mesh->draws.front().texture == 4);
}

} // namespace
