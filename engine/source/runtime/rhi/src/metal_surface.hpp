#pragma once

#include <SDL3/SDL_metal.h>

#include <cstdint>

namespace CA {
class MetalLayer;
}

namespace star::rhi {

[[nodiscard]] CA::MetalLayer *configureMetalLayer(SDL_MetalView view, bool vsync,
                                                  std::uint32_t drawable_count) noexcept;

} // namespace star::rhi
