#pragma once

#include "core/math.hpp"
#include "input/export.hpp"
#include "platform/window.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace star::input {

enum class ControlType : std::uint8_t { Key, MouseButton };

struct Control {
    ControlType type = ControlType::Key;
    // Platform keyboard scancode or mouse button code.
    std::uint32_t code = 0;

    friend auto operator<=>(const Control &, const Control &) = default;
};

enum class ActionType : std::uint8_t { Button, Axis1D, Axis2D };

struct Binding {
    Control control;
    math::Vec2 contribution{1.0F, 0.0F};
};

struct Action {
    std::string name;
    ActionType type = ActionType::Button;
    std::vector<Binding> bindings;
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
    // Configuration changes take effect at the next update.
    [[nodiscard]] bool setEnabled(std::string_view map, bool enabled);
    [[nodiscard]] bool rebind(std::string_view map, std::string_view action, std::size_t index, Control control);
    [[nodiscard]] ActionState read(std::string_view map, std::string_view action) const;

  private:
    struct MapState {
        ActionMap definition;
        std::vector<ActionState> actions;
    };

    PlayerInput() = default;
    void evaluate();

    std::vector<MapState> m_maps;
    std::set<Control> m_held_controls;
};

} // namespace star::input
