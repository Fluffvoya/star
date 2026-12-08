#include "asset-pipeline/cached_sprite_atlas_import.hpp"
#include "asset-pipeline/sprite_atlas_importer.hpp"
#include "test_support.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace star::asset_pipeline;

constexpr std::string_view atlas_yaml = R"yaml(
Type: SpriteAtlas
Version: 1
Properties:
  Pages:
    - {Name: main, Texture: 1234567890abcdef1234567890abcdef, Width: 256, Height: 128}
  Regions:
    - {Name: hero, Page: 0, Rect: [0, 0, 32, 48], Pivot: [0.5, 0], Shape: Box, ShapeSize: [16, 24]}
    - {Name: panel, Page: 0, Rect: [32, 0, 64, 32], Border: [8, 4, 8, 4]}
)yaml";

std::vector<std::byte> bytesOf(std::string_view text) {
    std::vector<std::byte> bytes;
    bytes.reserve(text.size());
    for (const char character : text) {
        bytes.push_back(std::byte(character));
    }
    return bytes;
}

} // namespace

STAR_TEST(sprite_atlas_importer_validates_pages_and_regions) {
    const auto imported = importSpriteAtlas(bytesOf(atlas_yaml));
    STAR_CHECK(imported.has_value());
    const auto atlas = star::readSpriteAtlas(*imported);
    STAR_CHECK(atlas && atlas->pages.size() == 1 && atlas->regions.size() == 2);
    STAR_CHECK(atlas->regions[0].physics_shape == star::SpritePhysicsShape::Box);

    // A region that falls outside its page must not reach the cache.
    const std::string outside = std::string(atlas_yaml) + "    - {Name: wide, Page: 0, Rect: [200, 0, 128, 32]}\n";
    const auto rejected = importSpriteAtlas(bytesOf(outside));
    STAR_CHECK(!rejected.has_value());
    STAR_CHECK(!rejected.error().message.empty());

    const auto empty = importSpriteAtlas({});
    STAR_CHECK(!empty.has_value());
    const auto garbage = importSpriteAtlas(bytesOf("Type: [unterminated\n"));
    STAR_CHECK(!garbage.has_value());
    const auto wrong_type = importSpriteAtlas(bytesOf("Type: Tileset\nVersion: 1\nProperties:\n  Pages:\n"
                                                      "    - {Name: main, Texture: 1234567890abcdef1234567890abcdef, "
                                                      "Width: 16, Height: 16}\n"));
    STAR_CHECK(!wrong_type.has_value());
}

STAR_TEST(sprite_atlas_importer_caches_by_source_meta_and_platform) {
    struct TemporaryCache {
        std::filesystem::path path = std::filesystem::temp_directory_path() / star::Guid::generate().toString();
        ~TemporaryCache() {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } directory;
    const DerivedDataCache cache(directory.path);
    const auto source = bytesOf(atlas_yaml);
    auto meta = readAssetMeta(R"(
StarFile: Meta
Guid: 7f2e3d4c5b6a79881f2e3d4c5b6a7988
Importer: star::SpriteAtlasImporter
ImporterVersion: 1
Settings: {}
)")
                    .value();

    const auto first = importCachedSpriteAtlas(source, meta, "windows", cache);
    STAR_CHECK(first.has_value());
    STAR_CHECK(!first->cache_hit);
    STAR_CHECK(first->atlas.pages.size() == 1 && first->atlas.regions[1].border[0] == 8);
    const auto hit = importCachedSpriteAtlas(source, meta, "windows", cache);
    STAR_CHECK(hit.has_value() && hit->cache_hit);
    STAR_CHECK(hit->atlas == first->atlas && hit->key == first->key);
    const auto stored = cache.read(first->key).value().value();
    const auto cooked = star::serialization::readBinary(stored);
    STAR_CHECK(cooked && star::readSpriteAtlas(*cooked) == first->atlas);

    // Another platform and another source must both miss the cache.
    const auto other_platform = importCachedSpriteAtlas(source, meta, "macos", cache);
    STAR_CHECK(other_platform.has_value() && !other_platform->cache_hit);
    STAR_CHECK(other_platform->key != first->key);
    const auto changed = bytesOf(std::string(atlas_yaml) + "    - {Name: coin, Page: 0, Rect: [0, 64, 16, 16]}\n");
    const auto changed_result = importCachedSpriteAtlas(changed, meta, "windows", cache);
    STAR_CHECK(changed_result.has_value() && !changed_result->cache_hit);
    STAR_CHECK(changed_result->atlas.regions.size() == 3);

    meta.importer_version = sprite_atlas_importer_version + 1;
    const auto stale = importCachedSpriteAtlas(source, meta, "windows", cache);
    STAR_CHECK(!stale.has_value());
    STAR_CHECK(stale.error().code == CachedSpriteAtlasErrorCode::InvalidMeta);

    meta.importer_version = sprite_atlas_importer_version;
    meta.importer = "star::AudioImporter";
    const auto wrong_importer = importCachedSpriteAtlas(source, meta, "windows", cache);
    STAR_CHECK(!wrong_importer.has_value());
    STAR_CHECK(wrong_importer.error().code == CachedSpriteAtlasErrorCode::InvalidMeta);
}
