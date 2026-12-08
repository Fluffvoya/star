#include "scene/sprite_snapshot.hpp"

#include "asset/tilemap_asset.hpp"
#include "scene/scene.hpp"
#include "serialization/archive.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string>

namespace star {
namespace {

math::Vec3 xyz(math::Mat4::Vector4 column) { return {column.x, column.y, column.z}; }

float columnLength(math::Mat4::Vector4 column) {
    return std::sqrt(column.x * column.x + column.y * column.y + column.z * column.z);
}

std::expected<std::string, SceneError> readText(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

std::expected<TilesetAsset, SceneError> loadTileset(const std::filesystem::path &path) {
    auto text = readText(path);
    if (!text) {
        return std::unexpected(text.error());
    }
    const auto document = serialization::readYaml(*text);
    if (!document) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    auto tileset = readTileset(*document);
    if (!tileset) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    return std::move(*tileset);
}

std::expected<TilemapAsset, SceneError> loadTilemap(const std::filesystem::path &path) {
    auto text = readText(path);
    if (!text) {
        return std::unexpected(text.error());
    }
    const auto document = serialization::readYaml(*text);
    if (!document) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    auto tilemap = readTilemap(*document);
    if (!tilemap) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    return std::move(*tilemap);
}

std::array<float, 4> tintFromRgba(std::uint32_t rgba) {
    constexpr float scale = 1.0F / 255.0F;
    return {static_cast<float>((rgba >> 24U) & 0xFFU) * scale, static_cast<float>((rgba >> 16U) & 0xFFU) * scale,
            static_cast<float>((rgba >> 8U) & 0xFFU) * scale, static_cast<float>(rgba & 0xFFU) * scale};
}

} // namespace

std::expected<SpriteScene, SceneError> buildSpriteScene(const Scene &scene,
                                                        const std::filesystem::path &content_directory) {
    SpriteScene result;
    try {
        for (const auto handle : scene.getObjects()) {
            const auto *object = scene.findObject(handle);
            if (object == nullptr || !object->isActiveInHierarchy() || object->isPendingDestroy()) {
                continue;
            }
            const auto &matrix = object->getWorldTransform().matrix;
            const math::Vec3 origin = xyz(matrix.columns[3]);
            const float scale_x = columnLength(matrix.columns[0]);
            const float scale_y = columnLength(matrix.columns[1]);

            if (const auto *sprite = scene.findComponent<SpriteRenderer2D>(handle);
                sprite != nullptr && sprite->region.empty()) {
                if (!std::isfinite(scale_x) || !std::isfinite(scale_y)) {
                    return std::unexpected(SceneError::InvalidComponent);
                }
                renderer::Sprite entry;
                const math::Vec2 size{sprite->size.x * std::abs(scale_x), sprite->size.y * std::abs(scale_y)};
                entry.size = size;
                entry.position = {origin.x - size.x * sprite->pivot.x, origin.y - size.y * sprite->pivot.y};
                entry.style.uv.minimum = sprite->uv_min;
                entry.style.uv.maximum = sprite->uv_max;
                if (sprite->flip_x) {
                    std::swap(entry.style.uv.minimum.x, entry.style.uv.maximum.x);
                }
                if (sprite->flip_y) {
                    std::swap(entry.style.uv.minimum.y, entry.style.uv.maximum.y);
                }
                entry.style.tint = sprite->tint;
                entry.layer = sprite->layer;
                entry.order = sprite->order;
                result.sort_by_y = result.sort_by_y || sprite->sort_by_y;
                result.sprites.push_back({sprite->atlas, entry});
            }

            const auto *tilemap = scene.findComponent<TilemapRenderer2D>(handle);
            if (tilemap == nullptr || content_directory.empty() || !tilemap->tilemap.isValid() ||
                !std::isfinite(tilemap->tile_size) || tilemap->tile_size <= 0.0F) {
                continue;
            }
            const auto map = loadTilemap(content_directory / (tilemap->tilemap.toString() + ".tilemap"));
            if (!map) {
                return std::unexpected(map.error());
            }
            const auto tileset = loadTileset(content_directory / map->tileset);
            if (!tileset) {
                return std::unexpected(tileset.error());
            }
            if (tileset->width == 0 || tileset->height == 0) {
                return std::unexpected(SceneError::InvalidComponent);
            }
            const float atlas_width = static_cast<float>(tileset->width);
            const float atlas_height = static_cast<float>(tileset->height);
            for (const auto &layer : map->layers) {
                for (std::uint32_t row = 0; row < map->height; ++row) {
                    for (std::uint32_t column = 0; column < map->width; ++column) {
                        const std::size_t index = static_cast<std::size_t>(row) * map->width + column;
                        if (index >= layer.cells.size() || layer.cells[index] == 0) {
                            continue;
                        }
                        const std::size_t tile_index = layer.cells[index] - 1;
                        if (tile_index >= tileset->tiles.size()) {
                            return std::unexpected(SceneError::InvalidComponent);
                        }
                        const auto &tile = tileset->tiles[tile_index];
                        renderer::Sprite entry;
                        entry.size = {tilemap->tile_size * std::abs(scale_x), tilemap->tile_size * std::abs(scale_y)};
                        entry.position = {origin.x + static_cast<float>(column) * entry.size.x,
                                          origin.y - static_cast<float>(row + 1) * entry.size.y};
                        entry.style.uv.minimum = {static_cast<float>(tile.rect[0]) / atlas_width,
                                                  static_cast<float>(tile.rect[1]) / atlas_height};
                        entry.style.uv.maximum = {static_cast<float>(tile.rect[0] + tile.rect[2]) / atlas_width,
                                                  static_cast<float>(tile.rect[1] + tile.rect[3]) / atlas_height};
                        entry.style.tint = tintFromRgba(tile.tint);
                        entry.layer = tilemap->layer;
                        entry.order = 0;
                        result.sort_by_y = result.sort_by_y || tilemap->sort_by_y;
                        result.sprites.push_back({tileset->atlas, entry});
                    }
                }
            }
        }
    } catch (...) {
        return std::unexpected(SceneError::ResourceExhausted);
    }
    return result;
}

} // namespace star
