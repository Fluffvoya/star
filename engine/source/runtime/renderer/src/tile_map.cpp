#include "renderer/tile_map.hpp"

#include "sprite_mesh_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <utility>

namespace star::renderer {
namespace {

std::uint32_t chunkCount(std::uint32_t tiles) {
    return tiles / TileMap::chunk_size + (tiles % TileMap::chunk_size != 0 ? 1 : 0);
}

std::size_t tileIndex(std::uint32_t x, std::uint32_t y) {
    return (y % TileMap::chunk_size) * TileMap::chunk_size + x % TileMap::chunk_size;
}

} // namespace

TileMap::TileMap(TileMapDescriptor descriptor, std::vector<Chunk> chunks)
    : m_descriptor(std::move(descriptor)), m_chunks(std::move(chunks)) {}

std::expected<TileMap, SpriteError> TileMap::create(TileMapDescriptor descriptor) {
    const auto size = descriptor.tile_size;
    if (descriptor.width == 0 || descriptor.height == 0 || size.x <= 0.0F || size.y <= 0.0F ||
        !std::isfinite(size.x * static_cast<float>(descriptor.width)) ||
        !std::isfinite(size.y * static_cast<float>(descriptor.height)) ||
        !std::ranges::all_of(descriptor.palette, detail::isValidSpriteStyle, &TileDefinition::style)) {
        return std::unexpected(SpriteError::InvalidInput);
    }
    const auto columns = static_cast<std::size_t>(chunkCount(descriptor.width));
    const auto rows = static_cast<std::size_t>(chunkCount(descriptor.height));
    if (rows > std::vector<Chunk>{}.max_size() / columns ||
        descriptor.palette.size() > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected(SpriteError::CapacityExceeded);
    }
    try {
        return TileMap(std::move(descriptor), std::vector<Chunk>(columns * rows));
    } catch (const std::bad_alloc &) {
        return std::unexpected(SpriteError::AllocationFailed);
    }
}

bool TileMap::setTile(std::uint32_t x, std::uint32_t y, std::uint32_t tile) {
    const auto index = chunkIndex(x / chunk_size, y / chunk_size);
    if (x >= m_descriptor.width || y >= m_descriptor.height || tile > m_descriptor.palette.size() ||
        index >= m_chunks.size()) {
        return false;
    }
    auto &chunk = m_chunks[index];
    auto &cell = chunk.tiles[tileIndex(x, y)];
    if (cell != tile) {
        cell = tile;
        chunk.dirty = true;
    }
    return true;
}

std::optional<std::uint32_t> TileMap::getTile(std::uint32_t x, std::uint32_t y) const {
    const auto index = chunkIndex(x / chunk_size, y / chunk_size);
    if (x >= m_descriptor.width || y >= m_descriptor.height || index >= m_chunks.size()) {
        return std::nullopt;
    }
    return m_chunks[index].tiles[tileIndex(x, y)];
}

bool TileMap::isSolid(std::uint32_t x, std::uint32_t y) const {
    const auto tile = getTile(x, y).value_or(0);
    return tile != 0 && m_descriptor.palette[tile - 1].solid;
}

std::uint32_t TileMap::chunkColumns() const noexcept { return chunkCount(m_descriptor.width); }
std::uint32_t TileMap::chunkRows() const noexcept { return chunkCount(m_descriptor.height); }

std::size_t TileMap::chunkIndex(std::uint32_t column, std::uint32_t row) const noexcept {
    return static_cast<std::size_t>(row) * chunkColumns() + column;
}

std::expected<std::size_t, SpriteError> TileMap::rebuildDirty() {
    try {
        std::vector<Sprite> sprites;
        std::size_t rebuilt = 0;
        const auto columns = chunkColumns();
        for (std::size_t index = 0; index < m_chunks.size(); ++index) {
            auto &chunk = m_chunks[index];
            if (!chunk.dirty) {
                continue;
            }
            const auto row = static_cast<std::uint32_t>(index / columns);
            const auto column = static_cast<std::uint32_t>(index % columns);
            sprites.clear();
            for (std::uint32_t offset = 0; offset < chunk.tiles.size(); ++offset) {
                const std::uint32_t tile = chunk.tiles[offset];
                if (tile == 0) {
                    continue;
                }
                const auto size = m_descriptor.tile_size;
                const math::Vec2 position{static_cast<float>(column * chunk_size + offset % chunk_size) * size.x,
                                          static_cast<float>(row * chunk_size + offset / chunk_size) * size.y};
                sprites.push_back({position, size, m_descriptor.palette[tile - 1].style});
            }
            auto mesh = buildSpriteMesh(sprites);
            if (!mesh) {
                return std::unexpected(mesh.error());
            }
            chunk.mesh = std::move(*mesh);
            chunk.dirty = false;
            ++rebuilt;
        }
        return rebuilt;
    } catch (const std::bad_alloc &) {
        return std::unexpected(SpriteError::AllocationFailed);
    }
}

const SpriteMesh *TileMap::getChunkMesh(std::uint32_t column, std::uint32_t row) const noexcept {
    const auto index = chunkIndex(column, row);
    return column < chunkColumns() && row < chunkRows() && index < m_chunks.size() ? &m_chunks[index].mesh : nullptr;
}

} // namespace star::renderer
