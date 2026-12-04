#include "test_support.hpp"

#include "asset/sprite_atlas_asset.hpp"

namespace {

constexpr std::string_view atlas_yaml = R"yaml(
Type: SpriteAtlas
Version: 1
Properties:
  Pages:
    - {Name: main, Texture: 1234567890abcdef1234567890abcdef, Width: 256, Height: 128}
    - {Name: extra, Texture: 0f1e2d3c4b5a69788796a5b4c3d2e1f0, Width: 64, Height: 64}
  Regions:
    - {Name: hero, Page: 0, Rect: [0, 0, 32, 48], Pivot: [0.5, 0], Border: [0, 0, 0, 0], Shape: Box, ShapeSize: [16, 24]}
    - {Name: panel, Page: 1, Rect: [8, 8, 48, 32], Pivot: [0.5, 0.5], Border: [8, 4, 8, 4], Shape: None, ShapeSize: [0, 0]}
    - {Name: coin, Page: 0, Rect: [32, 0, 16, 16], Pivot: [0.25, 0.75], Shape: Circle, ShapeSize: [8, 0]}
)yaml";

star::SpriteAtlasAsset sampleAtlas() {
    using namespace star;
    SpriteAtlasAsset atlas;
    atlas.pages.push_back({"main", *Guid::parse("1234567890abcdef1234567890abcdef"), 256, 128});
    atlas.pages.push_back({"extra", *Guid::parse("0f1e2d3c4b5a69788796a5b4c3d2e1f0"), 64, 64});
    atlas.regions.push_back({"hero", {0, 0, 32, 48}, {0.5F, 0.0F}, {}, SpritePhysicsShape::Box, {16.0F, 24.0F}, 0});
    atlas.regions.push_back({"panel", {8, 8, 48, 32}, {0.5F, 0.5F}, {8, 4, 8, 4}});
    atlas.regions.push_back({"coin", {32, 0, 16, 16}, {0.25F, 0.75F}, {}, SpritePhysicsShape::Circle, {8.0F, 0.0F}, 0});
    return atlas;
}

STAR_TEST(spriteAtlasRoundTripsThroughYamlAndCookedArchive) {
    const auto document = star::serialization::readYaml(atlas_yaml);
    STAR_CHECK(document);
    const auto atlas = star::readSpriteAtlas(*document);
    STAR_CHECK(atlas);
    STAR_CHECK(atlas->pages.size() == 2 && atlas->regions.size() == 3);
    STAR_CHECK(atlas->regions[0].name == "hero" && atlas->regions[0].physics_shape == star::SpritePhysicsShape::Box);
    STAR_CHECK(atlas->regions[0].pivot[1] == 0.0F && atlas->regions[0].physics_size[1] == 24.0F);
    STAR_CHECK(atlas->regions[1].border[0] == 8 && atlas->regions[1].border[3] == 4);
    STAR_CHECK(atlas->regions[1].page == 1 && atlas->regions[2].page == 0);
    STAR_CHECK(atlas->regions[2].physics_shape == star::SpritePhysicsShape::Circle);

    const auto stored = star::writeSpriteAtlas(*atlas);
    STAR_CHECK(stored);
    const auto yaml = star::serialization::writeYaml(*stored);
    STAR_CHECK(yaml);
    const auto parsed = star::serialization::readYaml(*yaml);
    STAR_CHECK(parsed && star::readSpriteAtlas(*parsed) == *atlas);
    const auto binary = star::serialization::writeBinary(*stored);
    STAR_CHECK(binary);
    const auto cooked = star::serialization::readBinary(*binary);
    STAR_CHECK(cooked && star::readSpriteAtlas(*cooked) == *atlas);
    STAR_CHECK(star::writeSpriteAtlas(sampleAtlas()).has_value());
}

STAR_TEST(spriteAtlasLooksUpPagesAndRegionsByName) {
    const auto atlas = sampleAtlas();
    const auto *hero = star::findSpriteRegion(atlas, "hero");
    STAR_CHECK(hero != nullptr && hero->rect[2] == 32);
    STAR_CHECK(star::findSpriteRegion(atlas, "missing") == nullptr);
    const auto *extra = star::findSpriteAtlasPage(atlas, "extra");
    STAR_CHECK(extra != nullptr && extra->width == 64);
    STAR_CHECK(star::findSpriteAtlasPage(atlas, "main")->texture == atlas.pages[0].texture);
    STAR_CHECK(star::findSpriteAtlasPage(atlas, "missing") == nullptr);
}

STAR_TEST(spriteAtlasRejectsInconsistentDocuments) {
    auto atlas = sampleAtlas();
    auto broken = atlas;
    broken.regions[1].name = "hero";
    STAR_CHECK(!star::writeSpriteAtlas(broken));
    broken = atlas;
    broken.regions[0].rect[2] = 260;
    STAR_CHECK(!star::writeSpriteAtlas(broken));
    broken = atlas;
    broken.regions[0].page = 5;
    STAR_CHECK(!star::writeSpriteAtlas(broken));
    broken = atlas;
    broken.regions[1].border[0] = 45;
    STAR_CHECK(!star::writeSpriteAtlas(broken));
    broken = atlas;
    broken.regions[0].pivot[0] = 1.5F;
    STAR_CHECK(!star::writeSpriteAtlas(broken));
    broken = atlas;
    broken.regions[0].physics_size[0] = 0.0F;
    STAR_CHECK(!star::writeSpriteAtlas(broken));
    broken = atlas;
    broken.pages.clear();
    STAR_CHECK(!star::writeSpriteAtlas(broken));
    broken = atlas;
    broken.pages[0].texture = {};
    STAR_CHECK(!star::writeSpriteAtlas(broken));
    broken = atlas;
    broken.regions[0].rect[2] = 0;
    STAR_CHECK(!star::writeSpriteAtlas(broken));

    constexpr std::string_view page_only = R"yaml(
Type: Tilemap
Version: 1
Properties:
  Pages:
    - {Name: main, Texture: 1234567890abcdef1234567890abcdef, Width: 16, Height: 16}
)yaml";
    const auto wrong_type = star::serialization::readYaml(page_only);
    STAR_CHECK(wrong_type);
    STAR_CHECK(!star::readSpriteAtlas(*wrong_type));
    auto wrong_version = star::serialization::readYaml(page_only);
    STAR_CHECK(wrong_version);
    wrong_version->type_name = "SpriteAtlas";
    wrong_version->version = 2;
    STAR_CHECK(!star::readSpriteAtlas(*wrong_version));
}

} // namespace
