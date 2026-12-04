#include "renderer/pixel_perfect_camera.hpp"

#include <algorithm>
#include <cmath>

namespace star::renderer {
namespace {

float unusedExtent(std::uint32_t viewport, float scaled_reference) {
    return std::max(0.0F, static_cast<float>(viewport) - scaled_reference);
}

} // namespace

std::expected<Camera2DView, Camera2DError>
pixelPerfectView(const PixelPerfectSettings &settings, std::uint32_t viewport_width, std::uint32_t viewport_height) {
    if (settings.reference_width == 0 || settings.reference_height == 0) {
        return std::unexpected(Camera2DError::InvalidReferenceResolution);
    }
    if (!std::isfinite(settings.pixels_per_unit) || settings.pixels_per_unit <= 0.0F) {
        return std::unexpected(Camera2DError::InvalidPixelsPerUnit);
    }
    if (viewport_width == 0 || viewport_height == 0) {
        return std::unexpected(Camera2DError::InvalidViewport);
    }
    const auto reference_width = static_cast<float>(settings.reference_width);
    const auto reference_height = static_cast<float>(settings.reference_height);
    // Fitting both axes keeps the whole reference frame visible; the other axis is letterboxed.
    const float fit = std::min(static_cast<float>(viewport_width) / reference_width,
                               static_cast<float>(viewport_height) / reference_height);
    Camera2DView view;
    view.target_width = settings.reference_width;
    view.target_height = settings.reference_height;
    // A window smaller than the reference cannot hold a whole pixel, so the target overflows instead
    // of resampling the art.
    view.scale = settings.integer_scaling ? std::max(1.0F, std::floor(fit)) : fit;
    view.orthographic_height = reference_height / settings.pixels_per_unit;
    view.orthographic_width = reference_width / settings.pixels_per_unit;
    view.pillarbox = unusedExtent(viewport_width, view.scale * reference_width);
    view.letterbox = unusedExtent(viewport_height, view.scale * reference_height);
    return view;
}

std::expected<Camera2DView, Camera2DError> orthographicView(float orthographic_height, std::uint32_t viewport_width,
                                                            std::uint32_t viewport_height) {
    if (!std::isfinite(orthographic_height) || orthographic_height <= 0.0F) {
        return std::unexpected(Camera2DError::InvalidOrthographicHeight);
    }
    if (viewport_width == 0 || viewport_height == 0) {
        return std::unexpected(Camera2DError::InvalidViewport);
    }
    Camera2DView view;
    view.target_width = viewport_width;
    view.target_height = viewport_height;
    view.orthographic_height = orthographic_height;
    view.orthographic_width =
        orthographic_height * static_cast<float>(viewport_width) / static_cast<float>(viewport_height);
    return view;
}

math::Vec2 snapToPixelGrid(math::Vec2 position, float pixels_per_unit) {
    if (!std::isfinite(pixels_per_unit) || pixels_per_unit <= 0.0F) {
        return position;
    }
    return {std::round(position.x * pixels_per_unit) / pixels_per_unit,
            std::round(position.y * pixels_per_unit) / pixels_per_unit};
}

math::Vec3 snapToPixelGrid(math::Vec3 position, float pixels_per_unit) {
    const auto snapped = snapToPixelGrid(math::Vec2{position.x, position.y}, pixels_per_unit);
    return {snapped.x, snapped.y, position.z};
}

} // namespace star::renderer
