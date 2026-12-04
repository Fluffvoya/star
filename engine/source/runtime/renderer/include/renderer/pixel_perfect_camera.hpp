#pragma once

#include "core/math.hpp"
#include "renderer/export.hpp"

#include <cstdint>
#include <expected>

namespace star::renderer {

enum class Camera2DError : std::uint8_t {
    InvalidReferenceResolution,
    InvalidPixelsPerUnit,
    InvalidViewport,
    InvalidOrthographicHeight,
};

// A fixed reference resolution that is magnified by whole pixels. The world extent of the view stays
// at reference / pixels_per_unit for every window size, so a sprite never covers a different number
// of texels when the window changes.
struct PixelPerfectSettings {
    std::uint32_t reference_width = 320;
    std::uint32_t reference_height = 180;
    float pixels_per_unit = 16.0F;
    // When true the magnification is a whole number and the leftover viewport is letterboxed.
    bool integer_scaling = true;
};

// Orthographic 2D view resolved for one viewport size.
struct Camera2DView {
    // Low resolution target that receives the scene before it is magnified.
    std::uint32_t target_width = 0;
    std::uint32_t target_height = 0;
    // Magnification from the target to the viewport. Whole numbers for a pixel perfect camera.
    float scale = 1.0F;
    // Full extent of the view in world units.
    float orthographic_height = 0.0F;
    float orthographic_width = 0.0F;
    // Unused viewport rows and columns. Split them evenly to centre the target.
    float letterbox = 0.0F;
    float pillarbox = 0.0F;
};

// Resolves a pixel perfect view. The projection aspect stays at the reference aspect ratio, so the
// target can be magnified by `scale` without resampling the world.
[[nodiscard]] STAR_RENDERER_API std::expected<Camera2DView, Camera2DError>
pixelPerfectView(const PixelPerfectSettings &settings, std::uint32_t viewport_width, std::uint32_t viewport_height);

// Resolves an orthographic view with a fixed vertical extent and the aspect ratio of the viewport.
[[nodiscard]] STAR_RENDERER_API std::expected<Camera2DView, Camera2DError>
orthographicView(float orthographic_height, std::uint32_t viewport_width, std::uint32_t viewport_height);

// Rounds a world position to the nearest render pixel. Snap the camera target with it so the view
// steps in whole pixels instead of sliding between them. A non-positive `pixels_per_unit` returns
// the input unchanged.
[[nodiscard]] STAR_RENDERER_API math::Vec2 snapToPixelGrid(math::Vec2 position, float pixels_per_unit);
// Snaps the horizontal axes and leaves the depth untouched.
[[nodiscard]] STAR_RENDERER_API math::Vec3 snapToPixelGrid(math::Vec3 position, float pixels_per_unit);

} // namespace star::renderer
