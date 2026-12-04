#pragma once

#include "renderer/pixel_perfect_camera.hpp"
#include "scene/components.hpp"
#include "scene/export.hpp"

#include <cstdint>
#include <expected>

namespace star {

// Resolves the orthographic view of a Camera2D for one viewport size. A PixelPerfectCamera2D on the
// same object replaces the vertical extent with the reference resolution and picks a whole pixel
// magnification; pass nullptr when the object has none.
[[nodiscard]] STAR_SCENE_API std::expected<renderer::Camera2DView, renderer::Camera2DError>
resolveCamera2DView(const Camera2D &camera, const PixelPerfectCamera2D *pixel_perfect, std::uint32_t viewport_width,
                    std::uint32_t viewport_height);

} // namespace star
