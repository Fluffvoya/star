#pragma once

#include "asset/export.hpp"
#include "core/guid.hpp"
#include "serialization/archive.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace star {

// Physics shape authored next to a region. Sizes are in page pixels so one pixels-per-unit converts
// both the render size and the collider.
enum class SpritePhysicsShape : std::uint8_t { None, Box, Circle };

// One packed page. Every region names the page it was packed into.
struct SpriteAtlasPage {
    std::string name;
    Guid texture;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    friend bool operator==(const SpriteAtlasPage &, const SpriteAtlasPage &) = default;
};

struct SpriteRegion {
    std::string name;
    // Pixel rectangle inside its page, top-left origin like the texture importer produces.
    std::array<std::uint32_t, 4> rect{};
    // Normalised origin inside the rectangle. 0.5, 0.5 is the centre and the y axis points up.
    std::array<float, 2> pivot{0.5F, 0.5F};
    // Nine slice margins in pixels, ordered left, bottom, right, top.
    std::array<std::uint32_t, 4> border{};
    SpritePhysicsShape physics_shape = SpritePhysicsShape::None;
    // Box half extents, or the radius in x for a circle, in pixels.
    std::array<float, 2> physics_size{};
    std::uint32_t page = 0;
    friend bool operator==(const SpriteRegion &, const SpriteRegion &) = default;
};

// The `.atlas` asset: a page list plus a named rectangle table. Regions carry the pivot, nine slice
// margins and physics shape that a `.sprite` would otherwise duplicate per slice.
struct SpriteAtlasAsset {
    static constexpr std::size_t max_pages = 8;
    static constexpr std::size_t max_regions = 4096;
    std::vector<SpriteAtlasPage> pages;
    std::vector<SpriteRegion> regions;
    friend bool operator==(const SpriteAtlasAsset &, const SpriteAtlasAsset &) = default;
};

[[nodiscard]] STAR_ASSET_API std::expected<SpriteAtlasAsset, serialization::ArchiveError>
readSpriteAtlas(const serialization::ArchiveDocument &document);
[[nodiscard]] STAR_ASSET_API std::expected<serialization::ArchiveDocument, serialization::ArchiveError>
writeSpriteAtlas(const SpriteAtlasAsset &atlas);

[[nodiscard]] STAR_ASSET_API const SpriteRegion *findSpriteRegion(const SpriteAtlasAsset &atlas,
                                                                  std::string_view name) noexcept;
[[nodiscard]] STAR_ASSET_API const SpriteAtlasPage *findSpriteAtlasPage(const SpriteAtlasAsset &atlas,
                                                                        std::string_view name) noexcept;

} // namespace star
