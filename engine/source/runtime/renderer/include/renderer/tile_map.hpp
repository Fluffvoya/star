#pragma once

#include "asset/tilemap_asset.hpp"
#include "renderer/sprite_mesh.hpp"

#include <cstddef>
#include <optional>

namespace star::renderer {

struct TileDefinition {
    SpriteStyle style;
    bool solid = false;
};

struct TileMapDescriptor {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    math::Vec2 tile_size{1.0F, 1.0F};
    std::vector<TileDefinition> palette;
};

class STAR_RENDERER_API TileMap final {
  public:
    static constexpr std::uint32_t chunk_size = 32;

    [[nodiscard]] static std::expected<TileMap, SpriteError> create(TileMapDescriptor descriptor);
    [[nodiscard]] static std::expected<TileMap, SpriteError> fromAsset(const TilemapAsset &map,
                                                                       const TilesetAsset &tileset, std::size_t layer,
                                                                       std::uint32_t texture,
                                                                       math::Vec2 tile_size = {1.0F, 1.0F});

    // Tile ID zero is empty. Palette entries have IDs starting at one.
    [[nodiscard]] bool setTile(std::uint32_t x, std::uint32_t y, std::uint32_t tile);
    [[nodiscard]] std::optional<std::uint32_t> getTile(std::uint32_t x, std::uint32_t y) const;
    [[nodiscard]] bool isSolid(std::uint32_t x, std::uint32_t y) const;
    [[nodiscard]] std::uint32_t chunkColumns() const noexcept;
    [[nodiscard]] std::uint32_t chunkRows() const noexcept;

    [[nodiscard]] std::expected<std::size_t, SpriteError> rebuildDirty();
    [[nodiscard]] const SpriteMesh *getChunkMesh(std::uint32_t column, std::uint32_t row) const noexcept;

  private:
    struct Chunk {
        std::array<std::uint32_t, chunk_size * chunk_size> tiles{};
        SpriteMesh mesh;
        bool dirty = false;
    };

    TileMap(TileMapDescriptor descriptor, std::vector<Chunk> chunks);
    [[nodiscard]] std::size_t chunkIndex(std::uint32_t column, std::uint32_t row) const noexcept;

    TileMapDescriptor m_descriptor;
    std::vector<Chunk> m_chunks;
};

// Merged boundary of every solid tile across all layers, in tile units scaled by tile_size.
// Y points up and row zero is the top of the map, so the map's bottom-left corner sits at the
// origin. Contours are closed and counter-clockwise, which makes chain normals point away from the
// solid area. Adjacent cells merge into single horizontal or vertical segments.
[[nodiscard]] STAR_RENDERER_API std::expected<std::vector<std::vector<math::Vec2>>, SpriteError>
solidTileContours(const TilemapAsset &map, const TilesetAsset &tileset, math::Vec2 tile_size = {1.0F, 1.0F});

} // namespace star::renderer
