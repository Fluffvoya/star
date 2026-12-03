#include "input/player_input.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace star::input {
namespace {

bool isValidControl(Control control) {
    return (control.type == ControlType::Key || control.type == ControlType::MouseButton) && control.code != 0;
}

bool isValidBinding(const Binding &binding) {
    return isValidControl(binding.control) && std::abs(binding.contribution.x) <= 1.0F &&
           std::abs(binding.contribution.y) <= 1.0F;
}

} // namespace

std::expected<PlayerInput, std::string> PlayerInput::create(std::vector<ActionMap> maps) {
    PlayerInput input;
    std::set<std::string_view> map_names;
    for (const auto &map : maps) {
        if (map.name.empty() || !map_names.insert(map.name).second) {
            return std::unexpected("Empty or duplicate action map name: " + map.name);
        }
        std::set<std::string_view> action_names;
        for (const auto &action : map.actions) {
            if (action.name.empty() || !action_names.insert(action.name).second) {
                return std::unexpected("Empty or duplicate action name in " + map.name + ": " + action.name);
            }
            if (!std::ranges::all_of(action.bindings, isValidBinding)) {
                return std::unexpected("Invalid binding for " + map.name + "/" + action.name);
            }
        }
    }
    input.m_maps.reserve(maps.size());
    for (auto &map : maps) {
        std::vector<ActionState> states(map.actions.size());
        input.m_maps.push_back({std::move(map), std::move(states)});
    }
    return input;
}

void PlayerInput::update(std::span<const WindowEvent> events) {
    for (auto &map : m_maps) {
        for (auto &state : map.actions) {
            state.pressed = false;
            state.released = false;
        }
    }
    evaluate();
    for (const auto &event : events) {
        bool changed = false;
        switch (event.type) {
        case WindowEventType::KeyDown:
            changed = !event.repeat && m_held_controls.insert({ControlType::Key, event.code}).second;
            break;
        case WindowEventType::KeyUp:
            changed = m_held_controls.erase({ControlType::Key, event.code}) != 0;
            break;
        case WindowEventType::MouseButtonDown:
            changed = m_held_controls.insert({ControlType::MouseButton, event.code}).second;
            break;
        case WindowEventType::MouseButtonUp:
            changed = m_held_controls.erase({ControlType::MouseButton, event.code}) != 0;
            break;
        case WindowEventType::FocusLost:
            changed = !m_held_controls.empty();
            m_held_controls.clear();
            break;
        default:
            break;
        }
        if (changed) {
            evaluate();
        }
    }
}

bool PlayerInput::setEnabled(std::string_view map, bool enabled) {
    const auto it = std::ranges::find_if(m_maps, [map](const auto &entry) { return entry.definition.name == map; });
    if (it == m_maps.end()) {
        return false;
    }
    it->definition.enabled = enabled;
    return true;
}

bool PlayerInput::rebind(std::string_view map, std::string_view action, std::size_t index, Control control) {
    const auto it = std::ranges::find_if(m_maps, [map](const auto &entry) { return entry.definition.name == map; });
    if (it == m_maps.end() || !isValidControl(control)) {
        return false;
    }
    auto &actions = it->definition.actions;
    const auto definition = std::ranges::find(actions, action, &Action::name);
    if (definition == actions.end() || index >= definition->bindings.size()) {
        return false;
    }
    definition->bindings[index].control = control;
    return true;
}

ActionState PlayerInput::read(std::string_view map, std::string_view action) const {
    const auto it = std::ranges::find_if(m_maps, [map](const auto &entry) { return entry.definition.name == map; });
    if (it == m_maps.end()) {
        return {};
    }
    const auto &actions = it->definition.actions;
    const auto definition = std::ranges::find(actions, action, &Action::name);
    if (definition == actions.end()) {
        return {};
    }
    return it->actions[static_cast<std::size_t>(definition - actions.begin())];
}

void PlayerInput::evaluate() {
    std::set<Control> consumed;
    for (auto &map : m_maps) {
        for (std::size_t index = 0; index < map.actions.size(); ++index) {
            const auto &action = map.definition.actions[index];
            auto &state = map.actions[index];
            math::Vec2 value;
            if (map.definition.enabled) {
                for (const auto &binding : action.bindings) {
                    if (consumed.contains(binding.control) || !m_held_controls.contains(binding.control)) {
                        continue;
                    }
                    if (action.type == ActionType::Button) {
                        value.x = 1.0F;
                        break;
                    }
                    value = value + binding.contribution;
                }
            }
            if (action.type != ActionType::Axis2D) {
                value.y = 0.0F;
            }
            const float magnitude = math::length(value);
            state.value = value / std::max(1.0F, magnitude);
            const bool held = magnitude > 0.0F;
            state.pressed |= held && !state.held;
            state.released |= !held && state.held;
            state.held = held;
        }
        if (map.definition.enabled) {
            for (const auto &action : map.definition.actions) {
                for (const auto &binding : action.bindings) {
                    consumed.insert(binding.control);
                }
            }
        }
    }
}

} // namespace star::input
