#include "renderer/sprite_mesh.hpp"

#include "sprite_mesh_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <tuple>

namespace star::renderer {
namespace {

bool isUnit(float value) { return value >= 0.0F && value <= 1.0F; }

bool isValidSprite(const Sprite &sprite) {
    const auto end = sprite.position + sprite.size;
    return sprite.size.x > 0.0F && sprite.size.y > 0.0F && std::isfinite(sprite.position.x) &&
           std::isfinite(sprite.position.y) && std::isfinite(end.x) && std::isfinite(end.y) &&
           detail::isValidSpriteStyle(sprite.style);
}

void appendSprite(SpriteMesh &mesh, const Sprite &sprite) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto first = static_cast<std::uint32_t>(mesh.indices.size());
    const auto start = sprite.position;
    const auto end = start + sprite.size;
    const auto &[uv, tint, texture, material] = sprite.style;
    mesh.vertices.insert(mesh.vertices.end(), {{start, uv.minimum, tint},
                                               {{end.x, start.y}, {uv.maximum.x, uv.minimum.y}, tint},
                                               {end, uv.maximum, tint},
                                               {{start.x, end.y}, {uv.minimum.x, uv.maximum.y}, tint}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    if (mesh.draws.empty() || mesh.draws.back().texture != texture || mesh.draws.back().material != material) {
        mesh.draws.push_back({texture, material, first, 6});
    } else {
        mesh.draws.back().index_count += 6;
    }
}

} // namespace

bool detail::isValidSpriteStyle(const SpriteStyle &style) {
    const auto &uv = style.uv;
    return isUnit(uv.minimum.x) && isUnit(uv.minimum.y) && isUnit(uv.maximum.x) && isUnit(uv.maximum.y) &&
           uv.minimum.x < uv.maximum.x && uv.minimum.y < uv.maximum.y && std::ranges::all_of(style.tint, isUnit);
}

std::expected<UvRect, SpriteError> atlasRegion(std::uint32_t width, std::uint32_t height, PixelRect rectangle) {
    if (rectangle.width == 0 || rectangle.height == 0 || rectangle.x >= width || rectangle.y >= height ||
        rectangle.width > width - rectangle.x || rectangle.height > height - rectangle.y) {
        return std::unexpected(SpriteError::InvalidInput);
    }
    const auto u = [width](std::uint32_t x) { return static_cast<float>(x) / static_cast<float>(width); };
    const auto v = [height](std::uint32_t y) { return static_cast<float>(y) / static_cast<float>(height); };
    UvRect result{{u(rectangle.x), v(rectangle.y)},
                  {u(rectangle.x + rectangle.width), v(rectangle.y + rectangle.height)}};
    if (result.minimum.x >= result.maximum.x || result.minimum.y >= result.maximum.y) {
        return std::unexpected(SpriteError::InvalidInput);
    }
    return result;
}

std::expected<SpriteMesh, SpriteError> buildSpriteMesh(std::span<const Sprite> sprites, bool sort_y) {
    if (sprites.size() > std::numeric_limits<std::uint32_t>::max() / 6) {
        return std::unexpected(SpriteError::CapacityExceeded);
    }
    try {
        std::vector<const Sprite *> sorted;
        sorted.reserve(sprites.size());
        for (const auto &sprite : sprites) {
            if (!isValidSprite(sprite)) {
                return std::unexpected(SpriteError::InvalidInput);
            }
            sorted.push_back(&sprite);
        }
        std::ranges::stable_sort(sorted, {}, [sort_y](const Sprite *sprite) {
            return std::tuple{sprite->layer, sprite->order, sort_y ? sprite->position.y + sprite->size.y : 0.0F,
                              sprite->style.material, sprite->style.texture};
        });
        SpriteMesh mesh;
        mesh.vertices.reserve(sprites.size() * 4);
        mesh.indices.reserve(sprites.size() * 6);
        for (const auto *sprite : sorted) {
            appendSprite(mesh, *sprite);
        }
        return mesh;
    } catch (const std::bad_alloc &) {
        return std::unexpected(SpriteError::AllocationFailed);
    }
}

} // namespace star::renderer
