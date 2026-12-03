#pragma once

#include "asset/export.hpp"
#include "core/guid.hpp"
#include "serialization/archive.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace star {

struct TileAssetEntry {
    std::string name;
    // Pixel coordinates and extent in the atlas.
    std::array<std::uint32_t, 4> rect{};
    // RGBA bytes, most significant byte first.
    std::uint32_t tint = 0xffffffffU;
    bool solid = false;
    friend bool operator==(const TileAssetEntry &, const TileAssetEntry &) = default;
};

struct TilesetAsset {
    Guid atlas;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<TileAssetEntry> tiles;
    friend bool operator==(const TilesetAsset &, const TilesetAsset &) = default;
};

struct TilemapLayerAsset {
    std::string name;
    // Row-major. Zero is empty. IDs start at one in the tileset's palette.
    std::vector<std::uint32_t> cells;
    friend bool operator==(const TilemapLayerAsset &, const TilemapLayerAsset &) = default;
};

struct TilemapAsset {
    static constexpr std::uint32_t max_extent = 256;
    static constexpr std::size_t max_layers = 16;
    // File name of the tileset next to the tilemap.
    std::string tileset;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<TilemapLayerAsset> layers;
    friend bool operator==(const TilemapAsset &, const TilemapAsset &) = default;
};

[[nodiscard]] STAR_ASSET_API std::expected<TilesetAsset, serialization::ArchiveError>
readTileset(const serialization::ArchiveDocument &document);
[[nodiscard]] STAR_ASSET_API std::expected<serialization::ArchiveDocument, serialization::ArchiveError>
writeTileset(const TilesetAsset &tileset);
[[nodiscard]] STAR_ASSET_API std::expected<TilemapAsset, serialization::ArchiveError>
readTilemap(const serialization::ArchiveDocument &document);
[[nodiscard]] STAR_ASSET_API std::expected<serialization::ArchiveDocument, serialization::ArchiveError>
writeTilemap(const TilemapAsset &tilemap);
[[nodiscard]] STAR_ASSET_API bool tilesFitPalette(const TilemapAsset &tilemap, const TilesetAsset &tileset);

} // namespace star
