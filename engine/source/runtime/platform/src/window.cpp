#include "platform/window.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace star {

struct Window::Impl final {
    SDL_Window *handle = nullptr;
    SDL_WindowID id = 0;
    std::string title;
    std::int32_t width = 0;
    std::int32_t height = 0;
    bool should_close = false;
    std::vector<WindowEvent> events;

    ~Impl() {
        if (handle != nullptr) {
            SDL_DestroyWindow(handle);
        }
    }
};

Window::Window(std::unique_ptr<Impl> implementation) : m_implementation(std::move(implementation)) {}

Window::~Window() = default;

Window::Window(Window &&) noexcept = default;

Window &Window::operator=(Window &&) noexcept = default;

std::span<const WindowEvent> Window::pollEvents() { return pollEvents(nullptr, nullptr); }

std::span<const WindowEvent> Window::pollEvents(NativeEventObserver observer, void *context) {
    if (!m_implementation) {
        return {};
    }

    m_implementation->events.clear();

    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (observer) {
            observer(&event, context);
        }
        if (event.type == SDL_EVENT_QUIT) {
            m_implementation->should_close = true;
            m_implementation->events.push_back(WindowEvent{WindowEventType::CloseRequested});
            continue;
        }

        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == m_implementation->id) {
            m_implementation->should_close = true;
            m_implementation->events.push_back(WindowEvent{WindowEventType::CloseRequested});
            continue;
        }

        if (event.type == SDL_EVENT_WINDOW_RESIZED && event.window.windowID == m_implementation->id) {
            m_implementation->width = std::max(event.window.data1, 0);
            m_implementation->height = std::max(event.window.data2, 0);
            m_implementation->events.push_back(WindowEvent{
                WindowEventType::Resized,
                static_cast<std::uint32_t>(m_implementation->width),
                static_cast<std::uint32_t>(m_implementation->height),
            });
            continue;
        }

        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && event.window.windowID == m_implementation->id) {
            m_implementation->events.push_back(WindowEvent{WindowEventType::FocusLost});
            continue;
        }

        if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
            event.key.windowID == m_implementation->id) {
            m_implementation->events.push_back(WindowEvent{
                .type = event.type == SDL_EVENT_KEY_DOWN ? WindowEventType::KeyDown : WindowEventType::KeyUp,
                .code = static_cast<std::uint32_t>(event.key.scancode),
                .modifiers = static_cast<std::uint32_t>(event.key.mod),
                .repeat = event.key.repeat,
            });
            continue;
        }

        if (event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == m_implementation->id) {
            m_implementation->events.push_back(WindowEvent{
                WindowEventType::MouseMotion,
                0,
                0,
                0,
                static_cast<std::uint32_t>(event.motion.state),
                event.motion.x,
                event.motion.y,
                event.motion.xrel,
                event.motion.yrel,
            });
            continue;
        }

        if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
            event.button.windowID == m_implementation->id) {
            m_implementation->events.push_back(WindowEvent{
                event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? WindowEventType::MouseButtonDown
                                                          : WindowEventType::MouseButtonUp,
                0,
                0,
                event.button.button,
                event.button.clicks,
                event.button.x,
                event.button.y,
            });
            continue;
        }

        if (event.type == SDL_EVENT_TEXT_INPUT && event.text.windowID == m_implementation->id) {
            const char *text = event.text.text;
            while (text != nullptr && *text != '\0') {
                const std::uint32_t codepoint = static_cast<std::uint32_t>(SDL_StepUTF8(&text, nullptr));
                m_implementation->events.push_back(WindowEvent{WindowEventType::TextInput, 0, 0, codepoint, 0});
            }
            continue;
        }

        if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.windowID == m_implementation->id) {
            m_implementation->events.push_back(WindowEvent{
                WindowEventType::MouseWheel,
                0,
                0,
                0,
                static_cast<std::uint32_t>(event.wheel.direction),
                event.wheel.x,
                event.wheel.y,
                event.wheel.mouse_x,
                event.wheel.mouse_y,
            });
        }
    }

    return m_implementation->events;
}

std::expected<void, PlatformError> Window::startTextInput() {
    if (!m_implementation) {
        return std::unexpected(PlatformError{"Window is not available"});
    }
    if (!SDL_StartTextInput(m_implementation->handle)) {
        return std::unexpected(PlatformError{SDL_GetError()});
    }
    return {};
}

std::expected<void, PlatformError> Window::presentSolidColor(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
    if (!m_implementation) {
        return std::unexpected(PlatformError{"Window is not available"});
    }

    SDL_Window *handle = m_implementation->handle;
    SDL_Surface *surface = SDL_GetWindowSurface(handle);
    if (surface == nullptr || !SDL_FillSurfaceRect(surface, nullptr, SDL_MapSurfaceRGB(surface, red, green, blue)) ||
        !SDL_UpdateWindowSurface(handle)) {
        return std::unexpected(PlatformError{SDL_GetError()});
    }
    return {};
}

bool Window::shouldClose() const { return !m_implementation || m_implementation->should_close; }

void *Window::getNativeHandle() const noexcept {
    return m_implementation ? static_cast<void *>(m_implementation->handle) : nullptr;
}

std::int32_t Window::getWidth() const { return m_implementation ? m_implementation->width : 0; }

std::int32_t Window::getHeight() const { return m_implementation ? m_implementation->height : 0; }

std::pair<std::int32_t, std::int32_t> Window::getPixelSize() const noexcept {
    int width = 0;
    int height = 0;
    if (m_implementation && (SDL_GetWindowFlags(m_implementation->handle) & SDL_WINDOW_MINIMIZED) == 0) {
        SDL_GetWindowSizeInPixels(m_implementation->handle, &width, &height);
    }
    return {width, height};
}

std::string_view Window::getTitle() const {
    return m_implementation ? std::string_view(m_implementation->title) : std::string_view{};
}

std::expected<std::unique_ptr<Window>, PlatformError> createWindow(const WindowDescriptor &descriptor) {
    if (descriptor.width <= 0 || descriptor.height <= 0) {
        return std::unexpected(PlatformError{"Window dimensions must be positive"});
    }

    auto implementation = std::make_unique<Window::Impl>();
    implementation->title = descriptor.title;
    implementation->width = descriptor.width;
    implementation->height = descriptor.height;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (descriptor.vulkan) {
        flags |= SDL_WINDOW_VULKAN;
    }
    implementation->handle =
        SDL_CreateWindow(implementation->title.c_str(), implementation->width, implementation->height, flags);

    if (implementation->handle == nullptr) {
        return std::unexpected(PlatformError{SDL_GetError()});
    }

    implementation->id = SDL_GetWindowID(implementation->handle);
    return std::make_unique<Window>(Window(std::move(implementation)));
}

} // namespace star
