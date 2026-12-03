#include "input/player_input.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace star::input {
namespace {

bool isValidBinding(const Binding &binding) {
    return binding.control.isValid() && std::abs(binding.contribution.x) <= 1.0F &&
           std::abs(binding.contribution.y) <= 1.0F && binding.dead_zone >= 0.0F && binding.dead_zone < 1.0F;
}

float applyDeadZone(float value, float dead_zone) {
    const float magnitude = std::max(0.0F, std::abs(value) - dead_zone) / (1.0F - dead_zone);
    return std::copysign(magnitude, value);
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
            std::set<std::string_view> binding_ids;
            if (action.type > ActionType::Axis2D || !std::ranges::all_of(action.bindings, [&](const Binding &binding) {
                    return isValidBinding(binding) && (binding.id.empty() || binding_ids.insert(binding.id).second);
                })) {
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
            changed = !event.repeat && updateControl(0, {ControlType::Key, event.code}, 1.0F);
            break;
        case WindowEventType::KeyUp:
            changed = updateControl(0, {ControlType::Key, event.code}, 0.0F);
            break;
        case WindowEventType::MouseButtonDown:
            changed = updateControl(0, {ControlType::MouseButton, event.code}, 1.0F);
            break;
        case WindowEventType::MouseButtonUp:
            changed = updateControl(0, {ControlType::MouseButton, event.code}, 0.0F);
            break;
        case WindowEventType::FocusLost:
            if (auto desktop = m_devices.find(0); desktop != m_devices.end()) {
                changed = !desktop->second.empty();
                desktop->second.clear();
            }
            break;
        case WindowEventType::GamepadButtonDown:
        case WindowEventType::GamepadButtonUp:
            changed =
                event.device_id != 0 && updateControl(event.device_id, {ControlType::GamepadButton, event.code},
                                                      event.type == WindowEventType::GamepadButtonDown ? 1.0F : 0.0F);
            break;
        case WindowEventType::GamepadAxisMotion:
            changed = event.device_id != 0 && std::isfinite(event.x) &&
                      updateControl(event.device_id, {ControlType::GamepadAxis, event.code},
                                    std::clamp(event.x, -1.0F, 1.0F));
            break;
        case WindowEventType::GamepadRemoved:
            changed = event.device_id != 0 && m_devices.erase(event.device_id) != 0;
            break;
        default:
            break;
        }
        if (changed) {
            evaluate();
        }
    }
}

void PlayerInput::setDesktopEnabled(bool enabled) {
    if (enabled) {
        m_devices.try_emplace(0);
    } else {
        m_devices.erase(0);
    }
}

bool PlayerInput::assignGamepad(std::uint32_t device_id) {
    return device_id != 0 && m_devices.try_emplace(device_id).second;
}

void PlayerInput::unassignGamepad(std::uint32_t device_id) {
    if (device_id != 0) {
        m_devices.erase(device_id);
    }
}

bool PlayerInput::updateControl(std::uint32_t device_id, Control control, float value) {
    const auto device = m_devices.find(device_id);
    if (device == m_devices.end() || !control.isValid()) {
        return false;
    }
    if (value == 0.0F) {
        return device->second.erase(control) != 0;
    }
    auto [entry, inserted] = device->second.try_emplace(control, value);
    if (inserted) {
        return true;
    }
    return std::exchange(entry->second, value) != value;
}

float PlayerInput::readControl(Control control) const {
    float value = 0.0F;
    for (const auto &[id, controls] : m_devices) {
        const auto entry = controls.find(control);
        if (entry != controls.end() && std::abs(entry->second) > std::abs(value)) {
            value = entry->second;
        }
    }
    return value;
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
    if (it == m_maps.end() || !control.isValid()) {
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

bool PlayerInput::rebind(std::string_view map, std::string_view action, std::string_view binding, Control control) {
    const auto it = std::ranges::find_if(m_maps, [map](const auto &entry) { return entry.definition.name == map; });
    if (it == m_maps.end() || binding.empty() || !control.isValid()) {
        return false;
    }
    auto &actions = it->definition.actions;
    const auto definition = std::ranges::find(actions, action, &Action::name);
    if (definition == actions.end()) {
        return false;
    }
    const auto entry = std::ranges::find(definition->bindings, binding, &Binding::id);
    if (entry == definition->bindings.end()) {
        return false;
    }
    entry->control = control;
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
                    if (consumed.contains(binding.control)) {
                        continue;
                    }
                    const float input = applyDeadZone(readControl(binding.control), binding.dead_zone);
                    if (input == 0.0F) {
                        continue;
                    }
                    if (action.type == ActionType::Button) {
                        value.x = 1.0F;
                        break;
                    }
                    value = value + binding.contribution * input;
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
