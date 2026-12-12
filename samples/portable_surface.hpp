#pragma once

#include "sample_render.hpp"

#include <SDL3/SDL.h>
#include <memory>
#include <vector>

namespace star::sample {

class PortableSurface {
  public:
    PortableSurface(WindowDescriptor descriptor, bool) {
        descriptor.vulkan = false;
        m_window = require(createWindow(descriptor), "Window creation failed");
        m_renderer.reset(SDL_CreateRenderer(static_cast<SDL_Window *>(m_window->getNativeHandle()), nullptr));
        if (!m_renderer) {
            throw std::runtime_error(SDL_GetError());
        }
        SDL_SetRenderVSync(m_renderer.get(), 1);
    }

    Window &window() { return *m_window; }
    SDL_Renderer *renderer() const { return m_renderer.get(); }
    const char *name() const { return SDL_GetRendererName(renderer()); }

    template <class Record> bool render(Record record) {
        int width = 0;
        int height = 0;
        if (!SDL_GetRenderOutputSize(renderer(), &width, &height) || width <= 0 || height <= 0) {
            return false;
        }
        SDL_SetRenderDrawColor(renderer(), 7, 12, 22, 255);
        if (!SDL_RenderClear(renderer())) {
            throw std::runtime_error(SDL_GetError());
        }
        record(renderer(), static_cast<float>(width), static_cast<float>(height));
        if (!SDL_RenderPresent(renderer())) {
            throw std::runtime_error(SDL_GetError());
        }
        return true;
    }

  private:
    std::unique_ptr<Window> m_window;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> m_renderer{nullptr, SDL_DestroyRenderer};
};

} // namespace star::sample
