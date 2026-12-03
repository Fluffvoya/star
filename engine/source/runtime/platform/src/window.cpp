#include "platform/window.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace star {
namespace {

static_assert(static_cast<int>(GamepadAxis::LeftX) == SDL_GAMEPAD_AXIS_LEFTX);
static_assert(static_cast<int>(GamepadAxis::RightTrigger) == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
static_assert(static_cast<int>(GamepadAxis::Count) <= SDL_GAMEPAD_AXIS_COUNT);
static_assert(static_cast<int>(GamepadButton::South) == SDL_GAMEPAD_BUTTON_SOUTH);
static_assert(static_cast<int>(GamepadButton::DpadRight) == SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
static_assert(static_cast<int>(GamepadButton::Count) <= SDL_GAMEPAD_BUTTON_COUNT);

float normalizeGamepadAxis(std::int16_t value) { return static_cast<float>(value) / (value < 0 ? 32768.0F : 32767.0F); }

} // namespace

struct Window::Impl final {
    SDL_Window *handle = nullptr;
    SDL_WindowID id = 0;
    std::string title;
    std::int32_t width = 0;
    std::int32_t height = 0;
    bool should_close = false;
    std::vector<WindowEvent> events;
    bool gamepads_initialized = false;
    bool scan_gamepads = false;
    std::map<SDL_JoystickID, std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)>> gamepads;

    void openGamepad(SDL_JoystickID device_id) {
        if (gamepads.contains(device_id)) {
            return;
        }
        std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)> gamepad(SDL_OpenGamepad(device_id), SDL_CloseGamepad);
        if (!gamepad) {
            return;
        }
        events.push_back({.type = WindowEventType::GamepadAdded, .device_id = device_id});
        for (std::uint32_t axis = 0; axis < static_cast<std::uint32_t>(GamepadAxis::Count); ++axis) {
            const auto value = SDL_GetGamepadAxis(gamepad.get(), static_cast<SDL_GamepadAxis>(axis));
            if (value != 0) {
                events.push_back({.type = WindowEventType::GamepadAxisMotion,
                                  .code = axis,
                                  .x = normalizeGamepadAxis(value),
                                  .device_id = device_id});
            }
        }
        for (std::uint32_t button = 0; button < static_cast<std::uint32_t>(GamepadButton::Count); ++button) {
            if (SDL_GetGamepadButton(gamepad.get(), static_cast<SDL_GamepadButton>(button))) {
                events.push_back({.type = WindowEventType::GamepadButtonDown, .code = button, .device_id = device_id});
            }
        }
        gamepads.emplace(device_id, std::move(gamepad));
    }

    void pollGamepadEvent(const SDL_Event &event) {
        switch (event.type) {
        case SDL_EVENT_GAMEPAD_ADDED:
            openGamepad(event.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (gamepads.erase(event.gdevice.which) != 0) {
                events.push_back({.type = WindowEventType::GamepadRemoved, .device_id = event.gdevice.which});
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (gamepads.contains(event.gbutton.which)) {
                events.push_back({.type = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN
                                              ? WindowEventType::GamepadButtonDown
                                              : WindowEventType::GamepadButtonUp,
                                  .code = event.gbutton.button,
                                  .device_id = event.gbutton.which});
            }
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (gamepads.contains(event.gaxis.which)) {
                events.push_back({.type = WindowEventType::GamepadAxisMotion,
                                  .code = event.gaxis.axis,
                                  .x = normalizeGamepadAxis(event.gaxis.value),
                                  .device_id = event.gaxis.which});
            }
            break;
        default:
            break;
        }
    }

    ~Impl() {
        gamepads.clear();
        if (gamepads_initialized) {
            SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        }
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
    if (std::exchange(m_implementation->scan_gamepads, false)) {
        int count = 0;
        std::unique_ptr<SDL_JoystickID, decltype(&SDL_free)> devices(SDL_GetGamepads(&count), SDL_free);
        for (int index = 0; devices && index < count; ++index) {
            m_implementation->openGamepad(devices.get()[index]);
        }
    }

    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (observer) {
            observer(&event, context);
        }
        if (m_implementation->gamepads_initialized) {
            m_implementation->pollGamepadEvent(event);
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
    if (descriptor.gamepads) {
        if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
            return std::unexpected(PlatformError{SDL_GetError()});
        }
        implementation->gamepads_initialized = true;
        implementation->scan_gamepads = true;
    }
    return std::make_unique<Window>(Window(std::move(implementation)));
}

} // namespace star
