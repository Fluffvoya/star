#pragma once

#include "core/math.hpp"
#include "renderer/export.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace star::renderer {

enum class SpriteError : std::uint8_t { InvalidInput, CapacityExceeded, AllocationFailed };

struct PixelRect {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct UvRect {
    math::Vec2 minimum;
    math::Vec2 maximum{1.0F, 1.0F};
};

[[nodiscard]] STAR_RENDERER_API std::expected<UvRect, SpriteError>
atlasRegion(std::uint32_t width, std::uint32_t height, PixelRect rectangle);

struct SpriteStyle {
    UvRect uv;
    std::array<float, 4> tint{1.0F, 1.0F, 1.0F, 1.0F};
    std::uint32_t texture = 0;
    std::uint32_t material = 0;
};

struct Sprite {
    // Top-left position and positive extent in the 2D coordinate space.
    math::Vec2 position;
    math::Vec2 size{1.0F, 1.0F};
    SpriteStyle style;
    std::int32_t layer = 0;
    std::int32_t order = 0;
};

struct SpriteVertex {
    math::Vec2 position;
    math::Vec2 uv;
    std::array<float, 4> tint;
};

struct SpriteDraw {
    std::uint32_t texture;
    std::uint32_t material;
    std::uint32_t first_index;
    std::uint32_t index_count;
};

struct SpriteMesh {
    std::vector<SpriteVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<SpriteDraw> draws;
};

// Layer and order sort first. Optional Y sorting uses the bottom edge of a sprite.
[[nodiscard]] STAR_RENDERER_API std::expected<SpriteMesh, SpriteError> buildSpriteMesh(std::span<const Sprite> sprites,
                                                                                       bool sort_y = false);

} // namespace star::renderer
