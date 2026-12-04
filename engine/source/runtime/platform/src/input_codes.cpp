#include "platform/input_codes.hpp"

#include <SDL3/SDL.h>

#include <array>

namespace star {

std::optional<std::uint32_t> findKeyScancode(std::string_view name) {
    if (name.find('\0') != std::string_view::npos) {
        return std::nullopt;
    }
    const auto value = SDL_GetScancodeFromName(std::string(name).c_str());
    return value == SDL_SCANCODE_UNKNOWN ? std::nullopt : std::optional(static_cast<std::uint32_t>(value));
}

std::optional<GamepadButton> findGamepadButton(std::string_view name) {
    if (name.find('\0') != std::string_view::npos) {
        return std::nullopt;
    }
    constexpr std::array<std::string_view, 4> face_buttons{"south", "east", "west", "north"};
    for (std::size_t index = 0; index < face_buttons.size(); ++index) {
        if (name == face_buttons[index]) {
            return static_cast<GamepadButton>(index);
        }
    }
    const auto value = SDL_GetGamepadButtonFromString(std::string(name).c_str());
    if (value < 0 || static_cast<std::uint32_t>(value) >= static_cast<std::uint32_t>(GamepadButton::Count)) {
        return std::nullopt;
    }
    return static_cast<GamepadButton>(value);
}

std::optional<GamepadAxis> findGamepadAxis(std::string_view name) {
    if (name.find('\0') != std::string_view::npos) {
        return std::nullopt;
    }
    const auto value = SDL_GetGamepadAxisFromString(std::string(name).c_str());
    if (value < 0 || static_cast<std::uint32_t>(value) >= static_cast<std::uint32_t>(GamepadAxis::Count)) {
        return std::nullopt;
    }
    return static_cast<GamepadAxis>(value);
}

} // namespace star
