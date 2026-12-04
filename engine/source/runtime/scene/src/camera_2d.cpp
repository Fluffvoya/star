#include "scene/camera_2d.hpp"

namespace star {

std::expected<renderer::Camera2DView, renderer::Camera2DError>
resolveCamera2DView(const Camera2D &camera, const PixelPerfectCamera2D *pixel_perfect, std::uint32_t viewport_width,
                    std::uint32_t viewport_height) {
    if (pixel_perfect == nullptr) {
        return renderer::orthographicView(camera.orthographic_height, viewport_width, viewport_height);
    }
    const renderer::PixelPerfectSettings settings{pixel_perfect->reference_width, pixel_perfect->reference_height,
                                                  pixel_perfect->pixels_per_unit, pixel_perfect->integer_scaling};
    return renderer::pixelPerfectView(settings, viewport_width, viewport_height);
}

} // namespace star
