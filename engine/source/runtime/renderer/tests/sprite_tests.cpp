#include "test_support.hpp"

#include "renderer/sprite_mesh.hpp"
#include "renderer/tile_map.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace {

using namespace star::renderer;

STAR_TEST(spriteAtlasConvertsOnlyNonEmptyInBoundsRegions) {
    const auto region = atlasRegion(64, 32, {16, 8, 32, 8});
    STAR_CHECK((region && region->minimum == star::math::Vec2{0.25F, 0.25F}));
    STAR_CHECK((region->maximum == star::math::Vec2{0.75F, 0.5F}));
    STAR_CHECK(!atlasRegion(32, 32, {16, 8, 32, 8}));
    STAR_CHECK(!atlasRegion(64, 32, {1, 4, 0, 8}));
    STAR_CHECK(!atlasRegion(0, 32, {0, 4, 1, 8}));
    STAR_CHECK(!atlasRegion(64, 32, {UINT32_MAX, 0, UINT32_MAX, 1}));
}

STAR_TEST(spriteMeshOrdersLayersAndBatchesConsecutiveMaterialsAndTextures) {
    Sprite top;
    top.layer = 1;
    top.position = {0.0F, 12.0F};
    Sprite back;
    back.position = {1.0F, 0.0F};
    Sprite same_draw = back;
    same_draw.position = {2.0F, 0.0F};
    Sprite different_texture = back;
    different_texture.style.texture = 5;
    different_texture.position = {3.0F, 0.0F};
    Sprite different_material = back;
    different_material.style.material = 1;
    different_material.position = {4.0F, 0.0F};
    const std::array input{top, different_texture, different_material, back, same_draw};
    const auto mesh = buildSpriteMesh(input);
    STAR_CHECK(mesh && mesh->vertices.size() == 20 && mesh->indices.size() == 30 && mesh->draws.size() == 4);
    STAR_CHECK(mesh->draws[0].first_index == 0 && mesh->draws[0].index_count == 12);
    STAR_CHECK(mesh->draws[1].texture == 5 && mesh->draws[1].first_index == 12);
    STAR_CHECK(mesh->draws[2].material == 1 && mesh->draws[2].index_count == 6);
    STAR_CHECK(mesh->vertices[0].position == back.position && mesh->vertices[4].position == same_draw.position);
    STAR_CHECK(mesh->vertices[16].position == top.position);
    auto invalid = top;
    invalid.position.x = std::numeric_limits<float>::infinity();
    STAR_CHECK(!buildSpriteMesh(std::span(&invalid, 1)));
}

STAR_TEST(spriteMeshSortsByBottomEdgeWhenRequested) {
    Sprite tall;
    tall.size.y = 10.0F;
    Sprite short_sprite;
    short_sprite.position.y = 4.0F;
    const std::array input{tall, short_sprite};
    const auto mesh = buildSpriteMesh(input, true);
    STAR_CHECK(mesh && mesh->vertices[0].position == short_sprite.position);
}

STAR_TEST(tileMapRebuildsOnlyChangedChunksAndPreservesPartialEdges) {
    const auto region = atlasRegion(32, 16, {16, 0, 16, 16});
    STAR_CHECK(region);
    TileDefinition tile;
    tile.style.uv = *region;
    tile.solid = true;
    auto map = TileMap::create({65, 33, {2.0F, 3.0F}, {tile}});
    STAR_CHECK(map && map->chunkColumns() == 3 && map->chunkRows() == 2);
    STAR_CHECK(!map->setTile(65, 0, 1) && !map->setTile(0, 0, 2) && !map->getTile(0, 33));
    STAR_CHECK(map->setTile(4, 5, 1) && map->setTile(64, 32, 1));
    STAR_CHECK(map->getTile(64, 32) == 1 && map->isSolid(64, 32) && !map->isSolid(63, 32));
    const auto first = map->rebuildDirty();
    STAR_CHECK(first && *first == 2);
    const auto mesh = map->getChunkMesh(2, 1);
    STAR_CHECK(mesh && mesh->vertices.size() == 4);
    STAR_CHECK((mesh->vertices.front().position == star::math::Vec2{128.0F, 96.0F}));
    STAR_CHECK(mesh->vertices.front().uv == region->minimum);
    const auto *unchanged = mesh->vertices.data();

    STAR_CHECK(map->setTile(4, 5, 0) && map->setTile(64, 32, 1));
    const auto updated = map->rebuildDirty();
    STAR_CHECK(updated && *updated == 1);
    STAR_CHECK(map->getChunkMesh(0, 0)->vertices.empty());
    STAR_CHECK(map->getChunkMesh(2, 1)->vertices.data() == unchanged);
    const auto clean = map->rebuildDirty();
    STAR_CHECK(clean && *clean == 0);
}

STAR_TEST(tileMapCreatesChunkMeshesFromAnAuthoredLayer) {
    star::TilesetAsset tileset{
        star::Guid::generate(),
        32,
        16,
        {{"Stone", {0, 0, 16, 16}, 0xff8000ffU, true}, {"Grass", {16, 0, 16, 16}, 0xffffffffU, false}}};
    star::TilemapAsset asset{"Terrain.tileset", 2, 2, {{"Ground", {0, 0, 1, 1}}, {"Grass", {0, 2, 0, 0}}}};
    auto ground = TileMap::fromAsset(asset, tileset, 0, 7, {2.0F, 3.0F});
    auto grass = TileMap::fromAsset(asset, tileset, 1, 7);
    STAR_CHECK(ground && grass);
    STAR_CHECK(ground->isSolid(0, 1) && !grass->isSolid(1, 0));
    STAR_CHECK(ground->rebuildDirty() == 1 && grass->rebuildDirty() == 1);
    const auto ground_mesh = ground->getChunkMesh(0, 0);
    const auto grass_mesh = grass->getChunkMesh(0, 0);
    STAR_CHECK(ground_mesh->draws.front().texture == 7 && ground_mesh->vertices.front().position.y == 3.0F);
    STAR_CHECK(ground_mesh->vertices.front().tint[1] == 128.0F / 255.0F);
    STAR_CHECK(grass_mesh->vertices.front().uv.x == 0.5F);
    asset.layers.front().cells.front() = 3;
    STAR_CHECK(!TileMap::fromAsset(asset, tileset, 0, 7));
    STAR_CHECK(!TileMap::fromAsset(asset, tileset, 2, 7));
}

STAR_TEST(solidTileContoursMergeRunsAndKeepSolidOnTheInside) {
    star::TilesetAsset tileset{
        star::Guid::generate(),
        32,
        16,
        {{"Stone", {0, 0, 16, 16}, 0xffffffffU, true}, {"Air", {16, 0, 16, 16}, 0xffffffffU, false}}};
    // Four columns of ground on the bottom row and a two-cell platform two rows above it.
    star::TilemapAsset level{"Terrain.tileset",
                             4,
                             4,
                             {{"Ground", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1}},
                              {"Platform", {0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}};
    const auto contours = solidTileContours(level, tileset);
    STAR_CHECK(contours.has_value());
    STAR_CHECK(contours->size() == 2);

    struct Box {
        star::math::Vec2 minimum;
        star::math::Vec2 maximum;
    };
    const auto bounds = [](const std::vector<star::math::Vec2> &contour) {
        Box box{contour.front(), contour.front()};
        for (const auto &point : contour) {
            box.minimum = {std::min(box.minimum.x, point.x), std::min(box.minimum.y, point.y)};
            box.maximum = {std::max(box.maximum.x, point.x), std::max(box.maximum.y, point.y)};
        }
        return box;
    };
    // Counter-clockwise winding keeps chain normals pointing away from the solid area.
    const auto area = [](const std::vector<star::math::Vec2> &contour) {
        float total = 0.0F;
        for (std::size_t index = 0; index < contour.size(); ++index) {
            const auto &current = contour[index];
            const auto &next = contour[(index + 1) % contour.size()];
            total += current.x * next.y - next.x * current.y;
        }
        return total * 0.5F;
    };

    const auto *ground = &(*contours)[0];
    const auto *platform = &(*contours)[1];
    if (bounds(*ground).minimum.y > bounds(*platform).minimum.y) {
        std::swap(ground, platform);
    }
    STAR_CHECK(ground->size() == 4);
    STAR_CHECK(platform->size() == 4);
    STAR_CHECK((bounds(*ground).minimum == star::math::Vec2{0.0F, 0.0F}));
    STAR_CHECK((bounds(*ground).maximum == star::math::Vec2{4.0F, 1.0F}));
    STAR_CHECK((bounds(*platform).minimum == star::math::Vec2{1.0F, 2.0F}));
    STAR_CHECK((bounds(*platform).maximum == star::math::Vec2{3.0F, 3.0F}));
    STAR_CHECK(area(*ground) > 0.0F && area(*platform) > 0.0F);

    const auto scaled = solidTileContours(level, tileset, {0.5F, 2.0F});
    STAR_CHECK(scaled);
    STAR_CHECK((bounds((*scaled)[0]).maximum.y == 6.0F || bounds((*scaled)[1]).maximum.y == 6.0F));

    star::TilemapAsset empty{"Terrain.tileset", 2, 2, {{"Ground", {0, 0, 0, 0}}}};
    const auto none = solidTileContours(empty, tileset);
    STAR_CHECK(none && none->empty());
    STAR_CHECK(!solidTileContours(level, tileset, {0.0F, 1.0F}));
    auto broken = level;
    broken.layers.front().cells.pop_back();
    STAR_CHECK(!solidTileContours(broken, tileset));
}

} // namespace
