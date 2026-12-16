#include "ui/ui_document.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <utility>

namespace star::ui {
namespace {

using namespace serialization;
using Mapping = ArchiveValue::Mapping;
using Sequence = ArchiveValue::Sequence;

constexpr std::array types{std::pair{"Panel", ElementType::Panel},
                           std::pair{"Image", ElementType::Image},
                           std::pair{"Text", ElementType::Text},
                           std::pair{"Button", ElementType::Button},
                           std::pair{"Toggle", ElementType::Toggle},
                           std::pair{"Slider", ElementType::Slider},
                           std::pair{"ScrollView", ElementType::ScrollView},
                           std::pair{"TextInput", ElementType::TextInput},
                           std::pair{"ListView", ElementType::ListView},
                           std::pair{"Dropdown", ElementType::Dropdown},
                           std::pair{"ProgressBar", ElementType::ProgressBar}};

std::optional<ElementType> elementType(std::string_view name) {
    const auto found = std::ranges::find_if(types, [&](const auto &type) { return type.first == name; });
    return found == types.end() ? std::nullopt : std::optional(found->second);
}

std::string_view trim(std::string_view input) {
    const auto first = input.find_first_not_of(" \r\n\t");
    return first == std::string_view::npos ? std::string_view{}
                                           : input.substr(first, input.find_last_not_of(" \r\n\t") - first + 1);
}

std::optional<float> number(std::string_view value) {
    if (value.empty()) {
        return {};
    }
    float result = 0.0F;
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(result) ? std::optional(result)
                                                                                  : std::nullopt;
}

std::optional<Dimension> dimension(std::string_view value) {
    const bool percent = value.ends_with('%');
    if (!percent && !value.ends_with("px")) {
        return {};
    }
    const auto pixels = number(value.substr(0, value.size() - (percent ? 1 : 2)));
    return pixels ? std::optional(Dimension{*pixels, percent ? DimensionUnit::Percent : DimensionUnit::Pixel})
                  : std::nullopt;
}

std::optional<Color> color(std::string_view value) {
    if (!value.starts_with('#') || (value.size() != 7 && value.size() != 9)) {
        return {};
    }
    Color result{0.0F, 0.0F, 0.0F, 1.0F};
    for (std::size_t channel = 0; channel < (value.size() - 1) / 2; ++channel) {
        const auto *first = value.data() + 1 + channel * 2;
        unsigned byte = 0;
        const auto parsed = std::from_chars(first, first + 2, byte, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != first + 2) {
            return {};
        }
        result[channel] = static_cast<float>(byte) / 255.0F;
    }
    return result;
}

std::optional<Alignment> alignment(std::string_view value) {
    constexpr std::array names{std::pair{"flex-start", Alignment::Start}, std::pair{"center", Alignment::Center},
                               std::pair{"flex-end", Alignment::End}, std::pair{"stretch", Alignment::Stretch},
                               std::pair{"space-between", Alignment::SpaceBetween}};
    const auto found = std::ranges::find_if(names, [&](const auto &item) { return item.first == value; });
    return found == names.end() ? std::nullopt : std::optional(found->second);
}

bool declaration(Style &style, std::string_view key, std::string_view value) {
    if (key == "width" || key == "height" || key == "left" || key == "top") {
        const auto size = dimension(value);
        if (!size || ((key == "width" || key == "height") && size->value < 0.0F)) {
            return false;
        }
        auto &target = key == "width"    ? style.width
                       : key == "height" ? style.height
                       : key == "left"   ? style.left
                                         : style.top;
        target = *size;
        return true;
    }
    if (key == "color" || key == "background-color") {
        auto &target = key == "color" ? style.foreground : style.background;
        target = color(value);
        return target.has_value();
    }
    if (key == "justify-content" || key == "align-items") {
        auto &target = key == "justify-content" ? style.justify : style.align;
        target = alignment(value);
        return target.has_value();
    }
    if (key == "flex-direction" && (value == "row" || value == "column")) {
        style.direction = value == "row" ? Direction::Row : Direction::Column;
        return true;
    }
    if (key == "position" && (value == "absolute" || value == "relative")) {
        style.absolute = value == "absolute";
        return true;
    }
    if (key == "display" && (value == "none" || value == "flex")) {
        style.hidden = value == "none";
        return true;
    }
    if (key == "flex-grow") {
        style.grow = number(value);
        return style.grow && *style.grow >= 0.0F;
    }
    const auto pixels = dimension(value);
    if (!pixels || pixels->unit != DimensionUnit::Pixel || pixels->value < 0.0F) {
        return false;
    }
    if (key == "padding") {
        style.padding = pixels->value;
    } else if (key == "margin") {
        style.margin = pixels->value;
    } else if (key == "gap") {
        style.gap = pixels->value;
    } else if (key == "font-size" && pixels->value > 0.0F) {
        style.font_size = pixels->value;
    } else {
        return false;
    }
    return true;
}

bool selector(StyleRule &rule, std::string_view name) {
    if (const auto split = name.find(':'); split != std::string_view::npos) {
        const auto pseudo = name.substr(split + 1);
        constexpr std::array names{std::pair{"hover", PseudoClass::Hover}, std::pair{"pressed", PseudoClass::Pressed},
                                   std::pair{"focus", PseudoClass::Focus},
                                   std::pair{"disabled", PseudoClass::Disabled}};
        const auto found = std::ranges::find_if(names, [&](const auto &item) { return item.first == pseudo; });
        if (found == names.end()) {
            return false;
        }
        rule.pseudo = found->second;
        name = name.substr(0, split);
    }
    if (name.empty() || name == "*") {
        return !name.empty() || rule.pseudo != PseudoClass::None;
    }
    if (name.starts_with('#') || name.starts_with('.')) {
        if (name.size() == 1 || name.find_first_of(" \t.#:", 1) != std::string_view::npos) {
            return false;
        }
        (name.starts_with('#') ? rule.id : rule.class_name) = name.substr(1);
        return true;
    }
    rule.type = elementType(name);
    return rule.type.has_value();
}

const ArchiveValue *member(const Mapping &mapping, std::string_view name) {
    const auto found = mapping.find(name);
    return found == mapping.end() ? nullptr : &found->second;
}

std::optional<std::string_view> scalar(const ArchiveValue &value) {
    if (const auto *plain = std::get_if<PlainScalar>(&value.value)) {
        return plain->text;
    }
    if (const auto *quoted = std::get_if<std::string>(&value.value)) {
        return *quoted;
    }
    return {};
}

bool readElement(const ArchiveValue &value, ElementIndex parent, std::vector<Element> &elements, unsigned depth) {
    const auto *mapping = std::get_if<Mapping>(&value.value);
    if (!mapping || depth > 64 || elements.size() >= 4096) {
        return false;
    }
    constexpr std::array<std::string_view, 6> keys{"Type", "Id", "Text", "OnClick", "Class", "Children"};
    for (const auto &[key, field] : *mapping) {
        if (std::ranges::find(keys, key) == keys.end()) {
            return false;
        }
    }
    const auto *type_field = member(*mapping, "Type");
    const auto type = type_field ? elementType(scalar(*type_field).value_or("")) : std::nullopt;
    if (!type) {
        return false;
    }
    Element element;
    element.type = *type;
    element.parent = parent;
    for (auto [name, destination] :
         {std::pair{"Id", &element.id}, {"Text", &element.text}, {"OnClick", &element.action}}) {
        if (const auto *field = member(*mapping, name)) {
            const auto text = scalar(*field);
            if (!text) {
                return false;
            }
            *destination = *text;
        }
    }
    if (const auto *classes = member(*mapping, "Class")) {
        const auto *sequence = std::get_if<Sequence>(&classes->value);
        if (!sequence) {
            return false;
        }
        for (const auto &entry : *sequence) {
            const auto text = scalar(entry);
            if (!text || text->empty()) {
                return false;
            }
            element.classes.emplace_back(*text);
        }
    }
    const auto index = elements.size();
    elements.push_back(std::move(element));
    if (const auto *children = member(*mapping, "Children")) {
        const auto *sequence = std::get_if<Sequence>(&children->value);
        return sequence && std::ranges::all_of(*sequence, [&](const auto &child) {
                   return readElement(child, index, elements, depth + 1);
               });
    }
    return true;
}

std::expected<std::vector<StyleRule>, UiError> parseStyle(std::string_view source, Sequence *output) {
    using Variables = std::map<std::string, std::string_view, std::less<>>;
    Variables variables;
    std::vector<StyleRule> rules;
    source = trim(source);
    while (!source.empty()) {
        if (source.starts_with("/*")) {
            const auto end = source.find("*/", 2);
            if (end == std::string_view::npos) {
                return std::unexpected(UiError::InvalidStyle);
            }
            source = trim(source.substr(end + 2));
            continue;
        }
        const auto open = source.find('{');
        const auto close = source.find('}');
        if (open == std::string_view::npos || close == std::string_view::npos || open >= close) {
            return std::unexpected(UiError::InvalidStyle);
        }
        const auto name = trim(source.substr(0, open));
        const bool root = name == ":root";
        Sequence declarations;
        StyleRule rule;
        if (!root && !selector(rule, name)) {
            return std::unexpected(UiError::InvalidStyle);
        }
        auto body = trim(source.substr(open + 1, close - open - 1));
        while (!body.empty()) {
            const auto end = body.find(';');
            const auto pair = body.substr(0, end);
            const auto colon = pair.find(':');
            if (colon == std::string_view::npos) {
                return std::unexpected(UiError::InvalidStyle);
            }
            const auto key = trim(pair.substr(0, colon));
            auto value = trim(pair.substr(colon + 1));
            if (root && key.starts_with("--") && key.size() > 2 && !value.empty()) {
                variables.insert_or_assign(std::string(key), value);
            } else {
                if (value.starts_with("var(") && value.ends_with(')')) {
                    const auto variable = variables.find(trim(value.substr(4, value.size() - 5)));
                    if (variable == variables.end()) {
                        return std::unexpected(UiError::InvalidStyle);
                    }
                    value = variable->second;
                }
                if (root || !declaration(rule.style, key, value)) {
                    return std::unexpected(UiError::InvalidStyle);
                }
                if (output) {
                    declarations.push_back({std::string(key)});
                    declarations.push_back({std::string(value)});
                }
            }
            body = end == std::string_view::npos ? std::string_view{} : trim(body.substr(end + 1));
        }
        if (!root) {
            if (output) {
                output->push_back(
                    {Mapping{{"Selector", {std::string(name)}}, {"Declarations", {std::move(declarations)}}}});
            }
            rules.push_back(std::move(rule));
        }
        source = trim(source.substr(close + 1));
    }
    return rules;
}

} // namespace

std::expected<std::vector<StyleRule>, UiError> readStyleSheet(std::string_view source) {
    return parseStyle(source, nullptr);
}

std::expected<ArchiveDocument, UiError> cookStyleSheet(std::string_view source) {
    Sequence rules;
    if (auto result = parseStyle(source, &rules); !result) {
        return std::unexpected(result.error());
    }
    return ArchiveDocument{"UIStyle", 1, {{"Rules", {std::move(rules)}}}};
}

std::expected<std::vector<StyleRule>, UiError> readStyleArchive(const ArchiveDocument &document) {
    const auto *value = member(document.fields, "Rules");
    const auto *rules = value ? std::get_if<Sequence>(&value->value) : nullptr;
    if (!rules || document.version != 1 || document.type_name != "UIStyle") {
        return std::unexpected(UiError::InvalidStyle);
    }
    std::vector<StyleRule> result;
    for (const auto &entry : *rules) {
        const auto *map = std::get_if<Mapping>(&entry.value);
        const auto *name = map ? member(*map, "Selector") : nullptr;
        const auto *list = map ? member(*map, "Declarations") : nullptr;
        const auto *fields = list ? std::get_if<Sequence>(&list->value) : nullptr;
        StyleRule rule;
        if (!name || !selector(rule, scalar(*name).value_or("")) || !fields || fields->size() % 2 != 0) {
            return std::unexpected(UiError::InvalidStyle);
        }
        for (std::size_t i = 0; i < fields->size(); i += 2) {
            if (!declaration(rule.style, scalar((*fields)[i]).value_or(""), scalar((*fields)[i + 1]).value_or(""))) {
                return std::unexpected(UiError::InvalidStyle);
            }
        }
        result.push_back(std::move(rule));
    }
    return result;
}

std::expected<std::vector<Element>, UiError> readDocument(const ArchiveDocument &document) {
    const auto *root = member(document.fields, "Root");
    std::vector<Element> result;
    if (document.type_name != "UIDocument" || document.version != 1 || document.fields.size() != 1 || !root ||
        !readElement(*root, no_element, result, 0)) {
        return std::unexpected(UiError::InvalidDocument);
    }
    return result;
}

} // namespace star::ui
