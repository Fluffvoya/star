#include "ui/ui_document.hpp"

#include "platform/input_codes.hpp"

#include <yoga/Yoga.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <set>
#include <utility>

namespace star::ui {
namespace {

void overlay(Style &base, const Style &over) {
    const auto update = [&](auto... member) {
        ((base.*member = (over.*member).has_value() ? over.*member : base.*member), ...);
    };
    update(&Style::width, &Style::height, &Style::left, &Style::top, &Style::padding, &Style::margin, &Style::gap,
           &Style::grow, &Style::font_size, &Style::direction, &Style::justify, &Style::align, &Style::foreground,
           &Style::background, &Style::absolute, &Style::hidden);
}

template <typename SetPixels, typename SetPercent>
void setDimension(YGNodeRef node, Dimension size, SetPixels pixels, SetPercent percent) {
    (size.unit == DimensionUnit::Pixel ? pixels : percent)(node, size.value);
}

YGAlign alignItems(Alignment alignment) {
    switch (alignment) {
    case Alignment::Start:
    case Alignment::SpaceBetween:
        return YGAlignFlexStart;
    case Alignment::Center:
        return YGAlignCenter;
    case Alignment::End:
        return YGAlignFlexEnd;
    case Alignment::Stretch:
        return YGAlignStretch;
    }
    return YGAlignStretch;
}

YGJustify justifyContent(Alignment alignment) {
    switch (alignment) {
    case Alignment::Start:
    case Alignment::Stretch:
        return YGJustifyFlexStart;
    case Alignment::Center:
        return YGJustifyCenter;
    case Alignment::End:
        return YGJustifyFlexEnd;
    case Alignment::SpaceBetween:
        return YGJustifySpaceBetween;
    }
    return YGJustifyFlexStart;
}

Rect intersection(Rect parent, Rect child) {
    const auto x = std::max(parent.x, child.x);
    const auto y = std::max(parent.y, child.y);
    return {x, y, std::max(0.0F, std::min(parent.x + parent.width, child.x + child.width) - x),
            std::max(0.0F, std::min(parent.y + parent.height, child.y + child.height) - y)};
}

bool interactive(ElementType type) {
    return type == ElementType::Button || type == ElementType::Toggle || type == ElementType::Slider ||
           type == ElementType::TextInput || type == ElementType::Dropdown;
}

bool validDocument(std::span<const Element> elements) {
    if (elements.empty() || elements.size() > 4096 || elements.front().parent != no_element) {
        return false;
    }
    std::set<std::string_view> ids;
    std::vector<unsigned> depth(elements.size());
    for (ElementIndex index = 0; index < elements.size(); ++index) {
        const auto &element = elements[index];
        if (!element.id.empty() && !ids.insert(element.id).second) {
            return false;
        }
        if (index > 0) {
            if (element.parent >= index || depth[element.parent] >= 64) {
                return false;
            }
            auto ancestor = index - 1;
            while (ancestor != no_element && ancestor != element.parent) {
                ancestor = elements[ancestor].parent;
            }
            if (ancestor == no_element) {
                return false;
            }
            depth[index] = depth[element.parent] + 1;
        }
    }
    return true;
}

math::Vec2 center(Rect bounds) { return {bounds.x + bounds.width * 0.5F, bounds.y + bounds.height * 0.5F}; }

} // namespace

struct UIDocument::State {
    State(std::vector<Element> data, std::vector<StyleRule> sheet)
        : elements(std::move(data)), rules(std::move(sheet)), nodes(elements.size()), views(elements.size()),
          path(elements.size()) {
        std::ranges::stable_sort(rules, {}, [](const StyleRule &rule) {
            return 100 * !rule.id.empty() + 10 * (!rule.class_name.empty() + (rule.pseudo != PseudoClass::None)) +
                   rule.type.has_value();
        });
        for (ElementIndex index = 0; index < nodes.size(); ++index) {
            nodes[index] = YGNodeNew();
            if (index > 0) {
                const auto parent = nodes[elements[index].parent];
                YGNodeInsertChild(parent, nodes[index], YGNodeGetChildCount(parent));
            }
        }
    }
    ~State() { YGNodeFreeRecursive(nodes.front()); }

    [[nodiscard]] bool enabled(ElementIndex index) const {
        for (; index != no_element; index = elements[index].parent) {
            if (!elements[index].enabled) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool available(ElementIndex index) const {
        return index != no_element && views[index].visible && views[index].clip.width > 0.0F &&
               views[index].clip.height > 0.0F && enabled(index);
    }

    [[nodiscard]] bool matches(const StyleRule &rule, ElementIndex index) const {
        const auto &element = elements[index];
        if ((rule.type && *rule.type != element.type) || (!rule.id.empty() && rule.id != element.id) ||
            (!rule.class_name.empty() &&
             std::ranges::find(element.classes, rule.class_name) == element.classes.end())) {
            return false;
        }
        switch (rule.pseudo) {
        case PseudoClass::None:
            return true;
        case PseudoClass::Hover:
            for (auto target = hover; target != no_element; target = elements[target].parent) {
                if (target == index) {
                    return true;
                }
            }
            return false;
        case PseudoClass::Pressed:
            return pressed == index;
        case PseudoClass::Focus:
            return focus == index;
        case PseudoClass::Disabled:
            return !views[index].enabled;
        }
        return false;
    }

    [[nodiscard]] ElementIndex hit(math::Vec2 position) const {
        for (auto index = views.size(); index > 0; --index) {
            if (available(index - 1) && views[index - 1].clip.contains(position)) {
                return index - 1;
            }
        }
        return no_element;
    }

    [[nodiscard]] ElementIndex actionTarget(ElementIndex index) const {
        for (; index != no_element; index = elements[index].parent) {
            if (available(index) && interactive(elements[index].type)) {
                return index;
            }
        }
        return no_element;
    }

    [[nodiscard]] bool route(EventType type, ElementIndex target, const WindowEvent &input,
                             const EventHandler &handler) {
        if (!handler || target == no_element) {
            return true;
        }
        Event event{type, EventPhase::Capture, target, target, input};
        std::size_t count = 0;
        for (auto index = target; index != no_element; index = elements[index].parent) {
            path[count++] = index;
        }
        for (std::size_t index = count; index > 1 && !event.stopped; --index) {
            event.current = path[index - 1];
            handler(event);
        }
        if (!event.stopped) {
            event.phase = EventPhase::Target;
            event.current = target;
            handler(event);
        }
        event.phase = EventPhase::Bubble;
        for (std::size_t index = 1; index < count && !event.stopped; ++index) {
            event.current = path[index];
            handler(event);
        }
        return !event.default_prevented;
    }

    void setFocus(ElementIndex target, const WindowEvent &input, const EventHandler &handler) {
        if (target != focus) {
            const auto previous = std::exchange(focus, target);
            static_cast<void>(route(EventType::Blur, previous, input, handler));
            static_cast<void>(route(EventType::Focus, focus, input, handler));
        }
    }

    [[nodiscard]] ElementIndex nextFocus(math::Vec2 direction) const {
        auto result = no_element;
        float score = std::numeric_limits<float>::infinity();
        for (ElementIndex index = 0; index < elements.size(); ++index) {
            if (index == focus || !available(index) || !interactive(elements[index].type)) {
                continue;
            }
            if (focus == no_element) {
                return index;
            }
            if (direction == math::Vec2{}) {
                if (index > focus) {
                    return index;
                }
                if (result == no_element) {
                    result = index;
                }
                continue;
            }
            const auto offset = center(views[index].bounds) - center(views[focus].bounds);
            const auto advance = math::dot(offset, direction);
            const auto candidate = advance + 2.0F * std::abs(math::cross(offset, direction));
            if (advance > 0.0F && candidate < score) {
                result = index;
                score = candidate;
            }
        }
        return result == no_element ? focus : result;
    }

    std::vector<Element> elements;
    std::vector<StyleRule> rules;
    std::vector<YGNodeRef> nodes;
    std::vector<NodeView> views;
    std::vector<ElementIndex> path;
    ElementIndex hover = no_element;
    ElementIndex pressed = no_element;
    ElementIndex focus = no_element;
    bool dispatching = false;
};

UIDocument::UIDocument(std::unique_ptr<State> state) : m_state(std::move(state)) {}
UIDocument::~UIDocument() = default;
UIDocument::UIDocument(UIDocument &&) noexcept = default;
UIDocument &UIDocument::operator=(UIDocument &&) noexcept = default;

std::expected<UIDocument, UiError> UIDocument::create(std::vector<Element> elements, std::vector<StyleRule> rules) {
    try {
        if (!validDocument(elements)) {
            return std::unexpected(UiError::InvalidDocument);
        }
        return UIDocument(std::make_unique<State>(std::move(elements), std::move(rules)));
    } catch (const std::bad_alloc &) {
        return std::unexpected(UiError::AllocationFailed);
    }
}

std::span<const Element> UIDocument::elements() const noexcept { return m_state->elements; }
std::span<const NodeView> UIDocument::views() const noexcept { return m_state->views; }

ElementIndex UIDocument::find(std::string_view id) const noexcept {
    const auto found = std::ranges::find(m_state->elements, id, &Element::id);
    return id.empty() || found == m_state->elements.end()
               ? no_element
               : static_cast<ElementIndex>(found - m_state->elements.begin());
}

ElementIndex UIDocument::focused() const noexcept { return m_state->focus; }

void UIDocument::setEnabled(ElementIndex index, bool enabled) noexcept {
    if (index < m_state->elements.size()) {
        m_state->elements[index].enabled = enabled;
    }
}

void UIDocument::setText(ElementIndex index, std::string text) {
    if (index < m_state->elements.size()) {
        m_state->elements[index].text = std::move(text);
    }
}

std::expected<void, UiError> UIDocument::layout(math::Vec2 size) {
    if (!(size.x > 0.0F) || !(size.y > 0.0F) || !std::isfinite(size.x) || !std::isfinite(size.y)) {
        return std::unexpected(UiError::InvalidSize);
    }
    auto &state = *m_state;
    for (ElementIndex index = 0; index < state.elements.size(); ++index) {
        const auto &element = state.elements[index];
        const auto node = state.nodes[index];
        auto &view = state.views[index];
        const auto *parent = index == 0 ? nullptr : &state.views[element.parent];
        view.enabled = element.enabled && (!parent || parent->enabled);
        Style style;
        for (const auto &rule : state.rules) {
            if (state.matches(rule, index)) {
                overlay(style, rule.style);
            }
        }
        overlay(style, element.style);
        view.visible = !style.hidden.value_or(false) && (!parent || parent->visible);
        view.foreground = style.foreground.value_or(parent ? parent->foreground : Color{1, 1, 1, 1});
        view.background = style.background.value_or(Color{});
        view.font_size = style.font_size.value_or(parent ? parent->font_size : 16.0F);
        YGNodeStyleSetDisplay(node, view.visible ? YGDisplayFlex : YGDisplayNone);
        YGNodeStyleSetWidthAuto(node);
        YGNodeStyleSetHeightAuto(node);
        if (style.width) {
            setDimension(node, *style.width, YGNodeStyleSetWidth, YGNodeStyleSetWidthPercent);
        }
        if (style.height) {
            setDimension(node, *style.height, YGNodeStyleSetHeight, YGNodeStyleSetHeightPercent);
        }
        if (!style.height && (element.type == ElementType::Text || interactive(element.type))) {
            YGNodeStyleSetMinHeight(node, view.font_size * 1.35F);
        } else {
            YGNodeStyleSetMinHeight(node, YGUndefined);
        }
        const auto position = [&](const auto value, YGEdge edge) {
            if (!value) {
                YGNodeStyleSetPosition(node, edge, YGUndefined);
            } else if (value->unit == DimensionUnit::Percent) {
                YGNodeStyleSetPositionPercent(node, edge, value->value);
            } else {
                YGNodeStyleSetPosition(node, edge, value->value);
            }
        };
        position(style.left, YGEdgeLeft);
        position(style.top, YGEdgeTop);
        YGNodeStyleSetPositionType(node,
                                   style.absolute.value_or(false) ? YGPositionTypeAbsolute : YGPositionTypeRelative);
        YGNodeStyleSetFlexDirection(node,
                                    style.direction == Direction::Row ? YGFlexDirectionRow : YGFlexDirectionColumn);
        YGNodeStyleSetAlignItems(node, alignItems(style.align.value_or(Alignment::Stretch)));
        YGNodeStyleSetJustifyContent(node, justifyContent(style.justify.value_or(Alignment::Start)));
        YGNodeStyleSetPadding(node, YGEdgeAll, style.padding.value_or(0.0F));
        YGNodeStyleSetMargin(node, YGEdgeAll, style.margin.value_or(0.0F));
        YGNodeStyleSetGap(node, YGGutterAll, style.gap.value_or(0.0F));
        YGNodeStyleSetFlexGrow(node, style.grow.value_or(0.0F));
    }

    YGNodeCalculateLayout(state.nodes.front(), size.x, size.y, YGDirectionLTR);
    const Rect viewport{0.0F, 0.0F, size.x, size.y};
    for (ElementIndex index = 0; index < state.elements.size(); ++index) {
        const auto node = state.nodes[index];
        auto &view = state.views[index];
        const auto *parent = index == 0 ? nullptr : &state.views[state.elements[index].parent];
        view.bounds = {(parent ? parent->bounds.x : 0.0F) + YGNodeLayoutGetLeft(node),
                       (parent ? parent->bounds.y : 0.0F) + YGNodeLayoutGetTop(node), YGNodeLayoutGetWidth(node),
                       YGNodeLayoutGetHeight(node)};
        view.clip = intersection(parent ? parent->clip : viewport, view.bounds);
    }
    return {};
}

ElementIndex UIDocument::dispatch(const WindowEvent &input, const EventHandler &handler) {
    auto &state = *m_state;
    if (state.dispatching) {
        return no_element;
    }
    state.dispatching = true;
    struct DispatchGuard {
        bool &active;
        ~DispatchGuard() { active = false; }
    } guard{state.dispatching};
    if (!state.available(state.focus)) {
        state.setFocus(no_element, input, handler);
    }
    if (input.type == WindowEventType::FocusLost) {
        state.hover = state.pressed = no_element;
        state.setFocus(no_element, input, handler);
        return no_element;
    }
    if (input.type == WindowEventType::MouseMotion || input.type == WindowEventType::MouseButtonDown ||
        input.type == WindowEventType::MouseButtonUp) {
        const auto hit = state.hit({input.x, input.y});
        state.hover = hit;
        if (input.type == WindowEventType::MouseMotion) {
            static_cast<void>(state.route(EventType::PointerMove, hit, input, handler));
            return no_element;
        }
        // Platform mouse button code 1 represents the primary button.
        if (input.code != 1) {
            return no_element;
        }
        const auto target = state.actionTarget(hit);
        if (input.type == WindowEventType::MouseButtonDown) {
            state.pressed = no_element;
            if (state.route(EventType::PointerDown, hit, input, handler) && state.available(target)) {
                state.pressed = target;
                state.setFocus(target, input, handler);
            } else if (target == no_element) {
                state.setFocus(no_element, input, handler);
            }
        } else {
            const auto pressed = std::exchange(state.pressed, no_element);
            if (state.route(EventType::PointerUp, hit, input, handler) && target != no_element && target == pressed &&
                state.available(target) && state.route(EventType::Click, target, input, handler)) {
                return target;
            }
        }
        return no_element;
    }
    if (input.type == WindowEventType::TextInput) {
        static_cast<void>(state.route(EventType::TextInput, state.focus, input, handler));
        return no_element;
    }

    bool activate = false;
    std::optional<math::Vec2> direction;
    if (input.type == WindowEventType::KeyDown) {
        if (!state.route(EventType::KeyDown, state.focus, input, handler) || input.repeat) {
            return no_element;
        }
        const auto key = [&](std::string_view name) { return findKeyScancode(name) == input.code; };
        if (key("Tab")) {
            direction = math::Vec2{};
        } else if (key("Up")) {
            direction = math::Vec2{0.0F, -1.0F};
        } else if (key("Down")) {
            direction = math::Vec2{0.0F, 1.0F};
        } else if (key("Left")) {
            direction = math::Vec2{-1.0F, 0.0F};
        } else if (key("Right")) {
            direction = math::Vec2{1.0F, 0.0F};
        } else {
            activate = key("Return") || key("Space");
        }
    } else if (input.type == WindowEventType::GamepadButtonDown) {
        switch (static_cast<GamepadButton>(input.code)) {
        case GamepadButton::DpadUp:
            direction = math::Vec2{0.0F, -1.0F};
            break;
        case GamepadButton::DpadDown:
            direction = math::Vec2{0.0F, 1.0F};
            break;
        case GamepadButton::DpadLeft:
            direction = math::Vec2{-1.0F, 0.0F};
            break;
        case GamepadButton::DpadRight:
            direction = math::Vec2{1.0F, 0.0F};
            break;
        case GamepadButton::South:
            activate = true;
            break;
        default:
            break;
        }
    }
    if (direction) {
        state.setFocus(state.nextFocus(*direction), input, handler);
    } else if (activate && state.available(state.focus) && state.route(EventType::Click, state.focus, input, handler)) {
        return state.focus;
    }
    return no_element;
}

} // namespace star::ui
