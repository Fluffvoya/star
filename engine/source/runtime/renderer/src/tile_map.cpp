#include "renderer/tile_map.hpp"

#include "sprite_mesh_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <new>
#include <utility>
#include <vector>

namespace star::renderer {
namespace {

std::uint32_t chunkCount(std::uint32_t tiles) {
    return tiles / TileMap::chunk_size + (tiles % TileMap::chunk_size != 0 ? 1 : 0);
}

std::size_t tileIndex(std::uint32_t x, std::uint32_t y) {
    return (y % TileMap::chunk_size) * TileMap::chunk_size + x % TileMap::chunk_size;
}

// Directed boundary edge on the tile corner lattice. Corners use integer tile coordinates with the
// origin at the bottom-left of the map, so an edge direction also identifies the outward side.
struct Corner {
    int x = 0;
    int y = 0;

    friend bool operator==(const Corner &, const Corner &) = default;
    friend auto operator<=>(const Corner &, const Corner &) = default;
};

struct BoundaryEdge {
    Corner from;
    Corner to;
};

int direction(const BoundaryEdge &edge) {
    if (edge.to.x > edge.from.x) {
        return 0;
    }
    if (edge.to.y > edge.from.y) {
        return 1;
    }
    if (edge.to.x < edge.from.x) {
        return 2;
    }
    return 3;
}

// Traces closed contours and drops collinear corners so neighbouring tiles share one segment.
std::expected<std::vector<std::vector<math::Vec2>>, SpriteError> linkContours(std::vector<BoundaryEdge> edges,
                                                                              math::Vec2 tile_size) {
    std::map<Corner, std::vector<std::size_t>> outgoing;
    for (std::size_t index = 0; index < edges.size(); ++index) {
        outgoing[edges[index].from].push_back(index);
    }
    std::vector<bool> used(edges.size(), false);
    std::vector<std::vector<math::Vec2>> contours;
    for (std::size_t start = 0; start < edges.size(); ++start) {
        if (used[start]) {
            continue;
        }
        std::vector<Corner> loop;
        const auto origin = edges[start].from;
        std::size_t current = start;
        while (true) {
            used[current] = true;
            loop.push_back(edges[current].from);
            const auto next = edges[current].to;
            if (next == origin) {
                break;
            }
            const auto candidates = outgoing.find(next);
            if (candidates == outgoing.end()) {
                return std::unexpected(SpriteError::InvalidInput);
            }
            // Prefer the left turn so diagonally touching cells stay in separate contours.
            const int incoming = direction(edges[current]);
            std::size_t chosen = edges.size();
            int best = 4;
            for (const auto candidate : candidates->second) {
                if (used[candidate]) {
                    continue;
                }
                const int turn = (direction(edges[candidate]) - incoming + 4) % 4;
                const int cost = turn == 1 ? 0 : (turn == 0 ? 1 : 2);
                if (cost < best) {
                    best = cost;
                    chosen = candidate;
                }
            }
            if (chosen == edges.size()) {
                return std::unexpected(SpriteError::InvalidInput);
            }
            current = chosen;
        }
        if (loop.size() < 4) {
            return std::unexpected(SpriteError::InvalidInput);
        }
        std::vector<Corner> collapsed;
        collapsed.reserve(loop.size());
        for (std::size_t index = 0; index < loop.size(); ++index) {
            const auto &previous = loop[(index + loop.size() - 1) % loop.size()];
            const auto &point = loop[index];
            const auto &following = loop[(index + 1) % loop.size()];
            const bool vertical = previous.x == point.x && point.x == following.x;
            const bool horizontal = previous.y == point.y && point.y == following.y;
            if (!vertical && !horizontal) {
                collapsed.push_back(point);
            }
        }
        if (collapsed.size() < 4) {
            return std::unexpected(SpriteError::InvalidInput);
        }
        auto &contour = contours.emplace_back();
        contour.reserve(collapsed.size());
        for (const auto &corner : collapsed) {
            contour.push_back({static_cast<float>(corner.x) * tile_size.x, static_cast<float>(corner.y) * tile_size.y});
        }
    }
    return contours;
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

std::expected<TileMap, SpriteError> TileMap::fromAsset(const TilemapAsset &map, const TilesetAsset &tileset,
                                                       std::size_t layer, std::uint32_t texture, math::Vec2 tile_size) {
    if (layer >= map.layers.size() || map.width == 0 || map.height == 0 || map.width > TilemapAsset::max_extent ||
        map.height > TilemapAsset::max_extent ||
        map.layers[layer].cells.size() != static_cast<std::size_t>(map.width) * map.height) {
        return std::unexpected(SpriteError::InvalidInput);
    }
    try {
        TileMapDescriptor descriptor{map.width, map.height, tile_size, {}};
        descriptor.palette.reserve(tileset.tiles.size());
        for (const auto &tile : tileset.tiles) {
            const auto [x, y, width, height] = tile.rect;
            const auto uv = atlasRegion(tileset.width, tileset.height, {x, y, width, height});
            if (!uv) {
                return std::unexpected(uv.error());
            }
            auto &entry = descriptor.palette.emplace_back(TileDefinition{{*uv, {}, texture, 0}, tile.solid});
            for (std::size_t channel = 0; channel < entry.style.tint.size(); ++channel) {
                entry.style.tint[channel] = static_cast<float>((tile.tint >> (24U - 8U * channel)) & 0xffU) / 255.0F;
            }
        }
        auto result = create(std::move(descriptor));
        if (!result) {
            return result;
        }
        const auto &cells = map.layers[layer].cells;
        for (std::uint32_t y = 0; y < map.height; ++y) {
            for (std::uint32_t x = 0; x < map.width; ++x) {
                if (!result->setTile(x, y, cells[static_cast<std::size_t>(y) * map.width + x])) {
                    return std::unexpected(SpriteError::InvalidInput);
                }
            }
        }
        return result;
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

std::expected<std::vector<std::vector<math::Vec2>>, SpriteError>
solidTileContours(const TilemapAsset &map, const TilesetAsset &tileset, math::Vec2 tile_size) {
    if (map.width == 0 || map.height == 0 || map.width > TilemapAsset::max_extent ||
        map.height > TilemapAsset::max_extent || map.layers.empty() || tile_size.x <= 0.0F || tile_size.y <= 0.0F ||
        !std::isfinite(tile_size.x) || !std::isfinite(tile_size.y)) {
        return std::unexpected(SpriteError::InvalidInput);
    }
    const auto cells = static_cast<std::size_t>(map.width) * map.height;
    if (std::ranges::any_of(map.layers,
                            [cells](const TilemapLayerAsset &layer) { return layer.cells.size() != cells; })) {
        return std::unexpected(SpriteError::InvalidInput);
    }
    try {
        // A cell is solid when any layer paints a solid tile there, matching the tile map editor.
        std::vector<bool> solid(cells, false);
        for (const auto &layer : map.layers) {
            for (std::size_t index = 0; index < cells; ++index) {
                const auto tile = layer.cells[index];
                if (tile != 0 && tile <= tileset.tiles.size()) {
                    solid[index] = solid[index] || tileset.tiles[tile - 1].solid;
                }
            }
        }
        const auto isSolid = [&](int x, int y) {
            return x >= 0 && y >= 0 && x < static_cast<int>(map.width) && y < static_cast<int>(map.height) &&
                   solid[static_cast<std::size_t>(y) * map.width + static_cast<std::size_t>(x)];
        };
        std::vector<BoundaryEdge> edges;
        for (int row = 0; row < static_cast<int>(map.height); ++row) {
            for (int column = 0; column < static_cast<int>(map.width); ++column) {
                if (!isSolid(column, row)) {
                    continue;
                }
                // Row zero is the top of the map, so the cell's world Y grows towards the map bottom.
                const int bottom = static_cast<int>(map.height) - row - 1;
                const int top = bottom + 1;
                const int left = column;
                const int right = column + 1;
                if (!isSolid(column, row - 1)) {
                    edges.push_back({{right, top}, {left, top}});
                }
                if (!isSolid(column, row + 1)) {
                    edges.push_back({{left, bottom}, {right, bottom}});
                }
                if (!isSolid(column - 1, row)) {
                    edges.push_back({{left, top}, {left, bottom}});
                }
                if (!isSolid(column + 1, row)) {
                    edges.push_back({{right, bottom}, {right, top}});
                }
            }
        }
        if (edges.empty()) {
            return std::vector<std::vector<math::Vec2>>{};
        }
        return linkContours(std::move(edges), tile_size);
    } catch (const std::bad_alloc &) {
        return std::unexpected(SpriteError::AllocationFailed);
    }
}

} // namespace star::renderer
