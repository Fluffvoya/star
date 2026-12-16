#include "input/input_actions.hpp"

#include "core/guid.hpp"
#include "platform/input_codes.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace star::input {
namespace {

using namespace serialization;
using Mapping = ArchiveValue::Mapping;
using Sequence = ArchiveValue::Sequence;

constexpr std::array<std::string_view, 4> control_types{"Key", "MouseButton", "GamepadButton", "GamepadAxis"};
constexpr std::array<std::string_view, 3> action_types{"Button", "Axis1D", "Axis2D"};

auto invalid(std::string path) {
    return std::unexpected(ArchiveError{ArchiveErrorCode::InvalidInput, std::move(path)});
}

const std::string *unknownField(const Mapping &mapping, std::initializer_list<std::string_view> names) {
    for (const auto &[key, value] : mapping) {
        if (std::ranges::find(names, key) == names.end()) {
            return &key;
        }
    }
    return nullptr;
}

template <class T> const T *field(const Mapping &mapping, std::string_view key) {
    const auto entry = mapping.find(key);
    return entry == mapping.end() ? nullptr : std::get_if<T>(&entry->second.value);
}

std::string_view scalar(const ArchiveValue &value) {
    if (const auto *quoted = std::get_if<std::string>(&value.value)) {
        return *quoted;
    }
    const auto *plain = std::get_if<PlainScalar>(&value.value);
    return plain == nullptr ? std::string_view{} : std::string_view(plain->text);
}

std::string_view text(const Mapping &mapping, std::string_view key) {
    const auto entry = mapping.find(key);
    return entry == mapping.end() ? std::string_view{} : scalar(entry->second);
}

template <class T> std::optional<T> number(std::string_view source) {
    if (source.empty()) {
        return std::nullopt;
    }
    T value{};
    const auto result = std::from_chars(source.data(), source.data() + source.size(), value);
    return result.ec == std::errc{} && result.ptr == source.data() + source.size() ? std::optional(value)
                                                                                   : std::nullopt;
}

template <class Enum, std::size_t Size>
std::optional<Enum> parseEnum(std::string_view name, const std::array<std::string_view, Size> &names) {
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (name == names[index]) {
            return static_cast<Enum>(index);
        }
    }
    return std::nullopt;
}

std::optional<Control> parseControl(std::string_view expression) {
    const auto separator = expression.find(':');
    if (separator == std::string_view::npos) {
        return std::nullopt;
    }
    const auto type = parseEnum<ControlType>(expression.substr(0, separator), control_types);
    const auto name = expression.substr(separator + 1);
    if (!type) {
        return std::nullopt;
    }
    switch (*type) {
    case ControlType::Key:
        if (const auto code = findKeyScancode(name)) {
            return Control{*type, *code};
        }
        break;
    case ControlType::MouseButton: {
        constexpr std::array<std::string_view, 5> mouse_buttons{"Left", "Middle", "Right", "X1", "X2"};
        for (std::size_t index = 0; index < mouse_buttons.size(); ++index) {
            if (name == mouse_buttons[index]) {
                return Control{*type, static_cast<std::uint32_t>(index + 1)};
            }
        }
        break;
    }
    case ControlType::GamepadButton:
        if (const auto button = findGamepadButton(name)) {
            return Control::gamepadButton(*button);
        }
        break;
    case ControlType::GamepadAxis:
        if (const auto axis = findGamepadAxis(name)) {
            return Control::gamepadAxis(*axis);
        }
        break;
    }
    return std::nullopt;
}

std::expected<Binding, ArchiveError> parseBinding(const ArchiveValue &value, const std::string &path) {
    const auto *fields = std::get_if<Mapping>(&value.value);
    if (fields == nullptr || text(*fields, "Id").empty()) {
        return invalid(path + "/Id");
    }
    if (const auto *key = unknownField(*fields, {"Id", "Control", "Contribution", "DeadZone"})) {
        return invalid(path + "/" + *key);
    }
    const auto control = parseControl(text(*fields, "Control"));
    if (!control) {
        return invalid(path + "/Control");
    }
    Binding binding{.control = *control, .id = std::string(text(*fields, "Id"))};
    if (fields->contains("Contribution")) {
        const auto *axis = field<Sequence>(*fields, "Contribution");
        if (axis == nullptr || axis->size() != 2) {
            return invalid(path + "/Contribution");
        }
        const auto x = number<float>(scalar(axis->front()));
        const auto y = number<float>(scalar(axis->back()));
        if (!x || !y) {
            return invalid(path + "/Contribution");
        }
        binding.contribution = {*x, *y};
    }
    if (fields->contains("DeadZone")) {
        const auto dead_zone = number<float>(text(*fields, "DeadZone"));
        if (!dead_zone) {
            return invalid(path + "/DeadZone");
        }
        binding.dead_zone = *dead_zone;
    }
    return binding;
}

std::expected<Action, ArchiveError> parseAction(const ArchiveValue &value, const std::string &path) {
    const auto *fields = std::get_if<Mapping>(&value.value);
    if (fields == nullptr || text(*fields, "Name").empty()) {
        return invalid(path + "/Name");
    }
    if (const auto *key = unknownField(*fields, {"Name", "Type", "Bindings", "Modifiers"})) {
        return invalid(path + "/" + *key);
    }
    const auto type = parseEnum<ActionType>(text(*fields, "Type"), action_types);
    if (!type) {
        return invalid(path + "/Type");
    }
    const auto *list = field<Sequence>(*fields, "Bindings");
    if (list == nullptr) {
        return invalid(path + "/Bindings");
    }
    Action action{std::string(text(*fields, "Name")), *type, {}};
    if (fields->contains("Modifiers")) {
        const auto *modifiers = field<Mapping>(*fields, "Modifiers");
        if (modifiers == nullptr) {
            return invalid(path + "/Modifiers");
        }
        if (const auto *key =
                unknownField(*modifiers, {"SmoothingSeconds", "HoldSeconds", "TapCount", "TapWindowSeconds"})) {
            return invalid(path + "/Modifiers/" + *key);
        }
        const auto read = [&]<class T>(std::string_view key, T &target) {
            if (modifiers->contains(key)) {
                const auto parsed = number<T>(text(*modifiers, key));
                if (!parsed) {
                    return false;
                }
                target = *parsed;
            }
            return true;
        };
        if (!read("SmoothingSeconds", action.modifiers.smoothing_seconds) ||
            !read("HoldSeconds", action.modifiers.hold_seconds) || !read("TapCount", action.modifiers.tap_count) ||
            !read("TapWindowSeconds", action.modifiers.tap_window_seconds)) {
            return invalid(path + "/Modifiers");
        }
    }
    for (std::size_t index = 0; index < list->size(); ++index) {
        auto binding = parseBinding((*list)[index], path + "/Bindings/" + std::to_string(index));
        if (!binding) {
            return std::unexpected(binding.error());
        }
        action.bindings.push_back(std::move(*binding));
    }
    return action;
}

std::expected<ActionMap, ArchiveError> parseMap(const ArchiveValue &value, const std::string &path) {
    const auto *fields = std::get_if<Mapping>(&value.value);
    if (fields == nullptr || text(*fields, "Name").empty()) {
        return invalid(path + "/Name");
    }
    if (const auto *key = unknownField(*fields, {"Name", "Enabled", "Actions"})) {
        return invalid(path + "/" + *key);
    }
    const auto enabled = text(*fields, "Enabled");
    if (fields->contains("Enabled") && enabled != "true" && enabled != "false") {
        return invalid(path + "/Enabled");
    }
    const auto *list = field<Sequence>(*fields, "Actions");
    if (list == nullptr) {
        return invalid(path + "/Actions");
    }
    ActionMap map{std::string(text(*fields, "Name")), enabled != "false", {}};
    for (std::size_t index = 0; index < list->size(); ++index) {
        auto action = parseAction((*list)[index], path + "/Actions/" + std::to_string(index));
        if (!action) {
            return std::unexpected(action.error());
        }
        map.actions.push_back(std::move(*action));
    }
    return map;
}

std::expected<ArchiveDocument, ArchiveError> readDocument(std::string_view source, std::string_view type) {
    auto document = serialization::readYaml(source);
    if (!document) {
        return document;
    }
    if (document->type_name != type) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::TypeMismatch, "/Type"});
    }
    if (document->version != 1) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::UnsupportedVersion, "/Version"});
    }
    return document;
}

std::expected<std::string, ArchiveError> readFile(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::OperationFailed, path.string()});
    }
    std::string source{std::istreambuf_iterator<char>(file), {}};
    if (file.bad()) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::OperationFailed, path.string()});
    }
    return source;
}

std::expected<void, ArchiveError> validateOverrides(std::span<const BindingOverride> overrides) {
    std::set<std::tuple<std::string_view, std::string_view, std::string_view>> seen;
    for (const auto &entry : overrides) {
        if (entry.map.empty() || entry.action.empty() || entry.binding.empty() || !entry.control.isValid() ||
            !seen.emplace(entry.map, entry.action, entry.binding).second) {
            return invalid("/Overrides");
        }
    }
    return {};
}

} // namespace

InputActions::InputActions(std::vector<ActionMap> maps) : m_maps(std::move(maps)) {}

std::expected<InputActions, ArchiveError> InputActions::readYaml(std::string_view source) {
    const auto document = serialization::readYaml(source);
    if (!document) {
        return std::unexpected(document.error());
    }
    return readArchive(*document);
}

std::expected<InputActions, ArchiveError> InputActions::readArchive(const ArchiveDocument &document) {
    if (document.type_name != "InputActions") {
        return std::unexpected(ArchiveError{ArchiveErrorCode::TypeMismatch, "/Type"});
    }
    if (document.version != 1) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::UnsupportedVersion, "/Version"});
    }
    if (const auto *key = unknownField(document.fields, {"Maps"})) {
        return invalid("/" + *key);
    }
    const auto *list = field<Sequence>(document.fields, "Maps");
    if (list == nullptr) {
        return invalid("/Maps");
    }
    std::vector<ActionMap> maps;
    for (std::size_t index = 0; index < list->size(); ++index) {
        auto map = parseMap((*list)[index], "/Maps/" + std::to_string(index));
        if (!map) {
            return std::unexpected(map.error());
        }
        maps.push_back(std::move(*map));
    }
    if (!PlayerInput::create(maps)) {
        return invalid("/Maps");
    }
    return InputActions(std::move(maps));
}

std::expected<InputActions, ArchiveError> InputActions::load(const std::filesystem::path &path) {
    const auto source = readFile(path);
    if (!source) {
        return std::unexpected(source.error());
    }
    return readYaml(*source);
}

std::expected<PlayerInput, ArchiveError> InputActions::createPlayer(std::span<const BindingOverride> overrides) const {
    if (const auto valid = validateOverrides(overrides); !valid) {
        return std::unexpected(valid.error());
    }
    auto player = PlayerInput::create(m_maps);
    if (!player) {
        return invalid("/Maps");
    }
    for (const auto &entry : overrides) {
        if (!player->rebind(entry.map, entry.action, entry.binding, entry.control)) {
            return invalid("/Overrides/" + entry.map + "/" + entry.action + "/" + entry.binding);
        }
    }
    return std::move(*player);
}

std::expected<std::vector<BindingOverride>, ArchiveError> loadBindingOverrides(const std::filesystem::path &path) {
    const auto source = readFile(path);
    if (!source) {
        return std::unexpected(source.error());
    }
    const auto document = readDocument(*source, "InputBindingOverrides");
    if (!document) {
        return std::unexpected(document.error());
    }
    const auto *list = field<Sequence>(document->fields, "Overrides");
    if (list == nullptr) {
        return invalid("/Overrides");
    }
    std::vector<BindingOverride> overrides;
    for (const auto &value : *list) {
        const auto *entry = std::get_if<Mapping>(&value.value);
        if (entry == nullptr) {
            return invalid("/Overrides");
        }
        const auto type = parseEnum<ControlType>(text(*entry, "ControlType"), control_types);
        const auto code = number<std::uint32_t>(text(*entry, "Code"));
        if (!type || !code) {
            return invalid("/Overrides/Control");
        }
        overrides.push_back({std::string(text(*entry, "Map")),
                             std::string(text(*entry, "Action")),
                             std::string(text(*entry, "Binding")),
                             {*type, *code}});
    }
    if (const auto valid = validateOverrides(overrides); !valid) {
        return std::unexpected(valid.error());
    }
    return overrides;
}

std::expected<void, ArchiveError> saveBindingOverrides(const std::filesystem::path &path,
                                                       std::span<const BindingOverride> overrides) {
    if (path.empty()) {
        return invalid("/Overrides");
    }
    if (const auto valid = validateOverrides(overrides); !valid) {
        return std::unexpected(valid.error());
    }
    Sequence list;
    for (const auto &entry : overrides) {
        Mapping map{
            {"Map", ArchiveValue{entry.map}},
            {"Action", ArchiveValue{entry.action}},
            {"Binding", ArchiveValue{entry.binding}},
            {"ControlType", ArchiveValue{std::string(control_types[static_cast<std::size_t>(entry.control.type)])}},
            {"Code", ArchiveValue{PlainScalar{std::to_string(entry.control.code)}}}};
        list.push_back(ArchiveValue{std::move(map)});
    }
    const auto yaml = writeYaml({"InputBindingOverrides", 1, {{"Overrides", ArchiveValue{std::move(list)}}}});
    if (!yaml) {
        return std::unexpected(yaml.error());
    }
    auto temporary = path;
    temporary += ".tmp-" + Guid::generate().toString();
    std::ofstream file(temporary, std::ios::binary);
    file << *yaml;
    file.close();
    std::error_code error;
    if (file) {
        std::filesystem::rename(temporary, path, error);
        if (!error) {
            return {};
        }
    }
    std::filesystem::remove(temporary, error);
    return std::unexpected(ArchiveError{ArchiveErrorCode::OperationFailed, path.string()});
}

} // namespace star::input
