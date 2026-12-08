#include "test_support.hpp"

#include "renderer/pixel_perfect_camera.hpp"

#include <array>
#include <cmath>
#include <utility>

namespace {

using star::math::Vec2;
using star::renderer::Camera2DError;
using star::renderer::PixelPerfectSettings;

constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 7> viewports{
    std::pair{1280U, 720U}, std::pair{1920U, 1080U}, std::pair{2560U, 1440U}, std::pair{1366U, 768U},
    std::pair{800U, 600U},  std::pair{640U, 360U},   std::pair{3840U, 2160U},
};

STAR_TEST(pixelPerfectViewMagnifiesTheReferenceByWholePixels) {
    const PixelPerfectSettings settings{320U, 180U, 16.0F, true};
    const auto base = star::renderer::pixelPerfectView(settings, 1280U, 720U);
    STAR_CHECK(base);
    STAR_CHECK(base->target_width == 320U && base->target_height == 180U);
    STAR_CHECK(base->scale == 4.0F);
    STAR_CHECK(base->orthographic_height == 180.0F / 16.0F);
    STAR_CHECK(base->orthographic_width == 320.0F / 16.0F);
    STAR_CHECK(base->letterbox == 0.0F && base->pillarbox == 0.0F);

    for (const auto &[width, height] : viewports) {
        const auto view = star::renderer::pixelPerfectView(settings, width, height);
        STAR_CHECK(view);
        // The magnification is a whole number for every window size.
        STAR_CHECK(std::abs(view->scale - std::floor(view->scale)) < 1e-6F);
        STAR_CHECK(view->scale >= 1.0F);
        // The target never covers more than the window, and the leftover is reported as bars.
        STAR_CHECK(view->scale * static_cast<float>(view->target_width) + view->pillarbox <=
                   static_cast<float>(width) + 1e-3F);
        STAR_CHECK(view->scale * static_cast<float>(view->target_height) + view->letterbox <=
                   static_cast<float>(height) + 1e-3F);
        // One axis always fills the window, so the bars are minimal for the chosen magnification.
        STAR_CHECK(view->pillarbox < static_cast<float>(view->target_width) * view->scale);
        STAR_CHECK(view->letterbox < static_cast<float>(view->target_height) * view->scale);
        // The world extent of the view is independent of the window size.
        STAR_CHECK(view->orthographic_height == base->orthographic_height);
        STAR_CHECK(view->orthographic_width == base->orthographic_width);
    }
    STAR_CHECK(star::renderer::pixelPerfectView(settings, 1366U, 768U)->scale == 4.0F);
    STAR_CHECK(star::renderer::pixelPerfectView(settings, 800U, 600U)->scale == 2.0F);
    STAR_CHECK(star::renderer::pixelPerfectView(settings, 3840U, 2160U)->scale == 12.0F);
}

STAR_TEST(pixelPerfectViewReportsTheLetterboxOfASixteenByNineWindowOnASquareMonitor) {
    const PixelPerfectSettings settings{320U, 180U, 16.0F, true};
    const auto view = star::renderer::pixelPerfectView(settings, 1366U, 768U);
    STAR_CHECK(view);
    // 1366 / 320 = 4.27 and 768 / 180 = 4.27 both floor to four, leaving 86 and 48 pixels.
    STAR_CHECK(view->scale == 4.0F);
    STAR_CHECK(view->pillarbox == 1366.0F - 1280.0F);
    STAR_CHECK(view->letterbox == 768.0F - 720.0F);
    const auto square = star::renderer::pixelPerfectView(settings, 800U, 800U);
    STAR_CHECK(square && square->scale == 2.0F && square->letterbox == 800.0F - 360.0F);
    STAR_CHECK(square->pillarbox == 800.0F - 640.0F);
}

STAR_TEST(pixelPerfectViewKeepsAWholePixelEvenInAWindowSmallerThanTheReference) {
    const PixelPerfectSettings settings{320U, 180U, 16.0F, true};
    const auto view = star::renderer::pixelPerfectView(settings, 200U, 120U);
    STAR_CHECK(view && view->scale == 1.0F && view->letterbox == 0.0F && view->pillarbox == 0.0F);
    // Without integer scaling the smaller of the two fits wins, which is the height here.
    const auto fractional = star::renderer::pixelPerfectView({320U, 180U, 16.0F, false}, 1366U, 768U);
    STAR_CHECK(fractional && std::abs(fractional->scale - 768.0F / 180.0F) < 1e-4F);
    STAR_CHECK(std::abs(fractional->letterbox) < 1e-3F);
    STAR_CHECK(std::abs(fractional->pillarbox - (1366.0F - 768.0F / 180.0F * 320.0F)) < 1e-3F);
    STAR_CHECK(fractional->scale != std::floor(fractional->scale));
}

STAR_TEST(pixelPerfectViewRejectsInvalidSettings) {
    const PixelPerfectSettings settings{320U, 180U, 16.0F, true};
    const auto no_width = star::renderer::pixelPerfectView({0U, 180U, 16.0F, true}, 1280U, 720U);
    STAR_CHECK(!no_width && no_width.error() == Camera2DError::InvalidReferenceResolution);
    const auto no_height = star::renderer::pixelPerfectView({320U, 0U, 16.0F, true}, 1280U, 720U);
    STAR_CHECK(!no_height && no_height.error() == Camera2DError::InvalidReferenceResolution);
    for (const float pixels_per_unit : {0.0F, -16.0F}) {
        const auto bad_scale = star::renderer::pixelPerfectView({320U, 180U, pixels_per_unit, true}, 1280U, 720U);
        STAR_CHECK(!bad_scale && bad_scale.error() == Camera2DError::InvalidPixelsPerUnit);
    }
    const auto no_viewport = star::renderer::pixelPerfectView(settings, 0U, 720U);
    STAR_CHECK(!no_viewport && no_viewport.error() == Camera2DError::InvalidViewport);
    const auto orthographic = star::renderer::orthographicView(0.0F, 1280U, 720U);
    STAR_CHECK(!orthographic && orthographic.error() == Camera2DError::InvalidOrthographicHeight);
}

STAR_TEST(orthographicViewFollowsTheViewportAspect) {
    const auto wide = star::renderer::orthographicView(10.0F, 1920U, 1080U);
    STAR_CHECK(wide && wide->orthographic_height == 10.0F &&
               std::abs(wide->orthographic_width - 160.0F / 9.0F) < 1e-4F);
    STAR_CHECK(wide->target_width == 1920U && wide->target_height == 1080U && wide->scale == 1.0F);
    STAR_CHECK(wide->letterbox == 0.0F && wide->pillarbox == 0.0F);
    const auto tall = star::renderer::orthographicView(10.0F, 720U, 1280U);
    STAR_CHECK(tall && std::abs(tall->orthographic_width - 5.625F) < 1e-4F);
}

STAR_TEST(snapToPixelGridStepsInWholePixelsAcrossWindowSizes) {
    const PixelPerfectSettings settings{320U, 180U, 16.0F, true};
    for (const auto &[width, height] : viewports) {
        const auto view = star::renderer::pixelPerfectView(settings, width, height);
        STAR_CHECK(view);
        for (int step = 0; step <= 400; ++step) {
            // A camera sweeping across the level in fractions of a pixel.
            const float position = static_cast<float>(step) * 0.037F;
            const auto snapped = star::renderer::snapToPixelGrid(Vec2{position, -position}, 16.0F);
            STAR_CHECK(std::abs(snapped.x * 16.0F - std::round(snapped.x * 16.0F)) < 1e-3F);
            STAR_CHECK(std::abs(snapped.y * 16.0F - std::round(snapped.y * 16.0F)) < 1e-3F);
            // A tile edge at x = 3 lands on a whole pixel of the low resolution target...
            const float target_pixels = (3.0F - snapped.x) * 16.0F;
            STAR_CHECK(std::abs(target_pixels - std::round(target_pixels)) < 1e-3F);
            // ...and stays on a whole pixel after the integer magnification.
            const float screen_pixels = target_pixels * view->scale;
            STAR_CHECK(std::abs(screen_pixels - std::round(screen_pixels)) < 1e-3F);
        }
    }
}

STAR_TEST(snapToPixelGridLeavesTheDepthAndUnsnappedInputAlone) {
    const auto snapped = star::renderer::snapToPixelGrid(star::math::Vec3{0.07F, 1.017F, -7.5F}, 16.0F);
    STAR_CHECK(std::abs(snapped.x - 0.0625F) < 1e-5F);
    STAR_CHECK(std::abs(snapped.y - 1.0F) < 1e-5F);
    STAR_CHECK(snapped.z == -7.5F);
    const Vec2 untouched = star::renderer::snapToPixelGrid(Vec2{0.031F, 1.017F}, 0.0F);
    STAR_CHECK(untouched.x == 0.031F && untouched.y == 1.017F);
}

} // namespace
