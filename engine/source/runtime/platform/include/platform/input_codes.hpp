#pragma once

#include "platform/window.hpp"

#include <optional>

namespace star {

[[nodiscard]] STAR_PLATFORM_API std::optional<std::uint32_t> findKeyScancode(std::string_view name);
[[nodiscard]] STAR_PLATFORM_API std::optional<GamepadButton> findGamepadButton(std::string_view name);
[[nodiscard]] STAR_PLATFORM_API std::optional<GamepadAxis> findGamepadAxis(std::string_view name);

} // namespace star
