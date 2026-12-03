#pragma once

#include "core/math.hpp"
#include "input/export.hpp"
#include "platform/window.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace star::input {

enum class ControlType : std::uint8_t { Key, MouseButton, GamepadButton, GamepadAxis };

struct Control {
    ControlType type = ControlType::Key;
    // Platform keyboard scancode, mouse button, gamepad button, or gamepad axis code.
    std::uint32_t code = 0;

    [[nodiscard]] static constexpr Control gamepadButton(GamepadButton button) {
        return {ControlType::GamepadButton, static_cast<std::uint32_t>(button)};
    }

    [[nodiscard]] static constexpr Control gamepadAxis(GamepadAxis axis) {
        return {ControlType::GamepadAxis, static_cast<std::uint32_t>(axis)};
    }

    [[nodiscard]] constexpr bool isValid() const {
        switch (type) {
        case ControlType::Key:
        case ControlType::MouseButton:
            return code != 0;
        case ControlType::GamepadButton:
            return code < static_cast<std::uint32_t>(GamepadButton::Count);
        case ControlType::GamepadAxis:
            return code < static_cast<std::uint32_t>(GamepadAxis::Count);
        }
        return false;
    }

    friend auto operator<=>(const Control &, const Control &) = default;
};

enum class ActionType : std::uint8_t { Button, Axis1D, Axis2D };

struct Binding {
    Control control;
    math::Vec2 contribution{1.0F, 0.0F};
    float dead_zone = 0.0F;
    std::string id{};
};

struct ActionModifiers {
    float smoothing_seconds = 0.0F;
    float hold_seconds = 0.0F;
    std::uint32_t tap_count = 1;
    float tap_window_seconds = 0.3F;
};

struct Action {
    std::string name;
    ActionType type = ActionType::Button;
    std::vector<Binding> bindings;
    ActionModifiers modifiers{};
};

struct ActionMap {
    std::string name;
    bool enabled = true;
    std::vector<Action> actions;
};

struct ActionState {
    math::Vec2 value;
    bool held = false;
    bool pressed = false;
    bool released = false;
};

class STAR_INPUT_API PlayerInput {
  public:
    // Construct and use on the thread polling the window. Maps consume their bound controls in order.
    [[nodiscard]] static std::expected<PlayerInput, std::string> create(std::vector<ActionMap> maps);

    // Call once per frame with the events for this player. A tap can set both edge flags in one frame.
    void update(std::span<const WindowEvent> events);
    // Elapsed time since the preceding update, before applying this frame's events.
    void update(std::span<const WindowEvent> events, float elapsed_seconds);
    // Configuration changes take effect at the next update.
    [[nodiscard]] bool setEnabled(std::string_view map, bool enabled);
    [[nodiscard]] bool rebind(std::string_view map, std::string_view action, std::size_t index, Control control);
    [[nodiscard]] bool rebind(std::string_view map, std::string_view action, std::string_view binding, Control control);
    // Desktop input is enabled by default. Assign gamepads by their GamepadAdded event's instance ID.
    void setDesktopEnabled(bool enabled);
    [[nodiscard]] bool assignGamepad(std::uint32_t device_id);
    void unassignGamepad(std::uint32_t device_id);
    [[nodiscard]] ActionState read(std::string_view map, std::string_view action) const;

  private:
    struct ActionRuntime {
        ActionState state;
        math::Vec2 raw_value;
        float hold_elapsed = 0.0F;
        float tap_elapsed = 0.0F;
        std::uint32_t taps = 0;
        bool raw_held = false;

        void applyButton(const ActionModifiers &modifiers, bool down);
        void advance(const ActionModifiers &modifiers, float elapsed_seconds);
        void setHeld(bool held);
    };

    struct MapState {
        ActionMap definition;
        std::vector<ActionRuntime> actions;
    };

    PlayerInput() = default;
    bool updateControl(std::uint32_t device_id, Control control, float value);
    [[nodiscard]] float readControl(Control control) const;
    void evaluate();

    std::vector<MapState> m_maps;
    // Device zero represents the keyboard and mouse for this window.
    std::map<std::uint32_t, std::map<Control, float>> m_devices{{0, {}}};
};

} // namespace star::input
