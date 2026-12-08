#include "metal_surface.hpp"

#import <QuartzCore/CAMetalLayer.h>

namespace star::rhi {

CA::MetalLayer *configureMetalLayer(SDL_MetalView view, bool vsync, std::uint32_t drawable_count) noexcept {
    auto *native_layer = SDL_Metal_GetLayer(view);
    auto *layer = (__bridge CAMetalLayer *)native_layer;
    layer.displaySyncEnabled = vsync;
    layer.maximumDrawableCount = drawable_count;
    return static_cast<CA::MetalLayer *>(native_layer);
}

} // namespace star::rhi
