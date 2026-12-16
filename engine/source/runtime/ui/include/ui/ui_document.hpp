#pragma once

#include "core/math.hpp"
#include "platform/window.hpp"
#include "serialization/archive.hpp"
#include "ui/export.hpp"

#include <array>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace star::ui {

using ElementIndex = std::size_t;
inline constexpr ElementIndex no_element = static_cast<ElementIndex>(-1);

enum class ElementType {
    Panel,
    Image,
    Text,
    Button,
    Toggle,
    Slider,
    ScrollView,
    TextInput,
    ListView,
    Dropdown,
    ProgressBar
};
enum class UiError { InvalidDocument, InvalidStyle, InvalidSize, AllocationFailed };
enum class DimensionUnit { Pixel, Percent };
enum class Direction { Row, Column };
enum class Alignment { Start, Center, End, Stretch, SpaceBetween };

struct Dimension {
    float value;
    DimensionUnit unit = DimensionUnit::Pixel;
};

using Color = std::array<float, 4>;

struct Style {
    std::optional<Dimension> width, height, left, top;
    std::optional<float> padding, margin, gap, grow, font_size;
    std::optional<Direction> direction;
    std::optional<Alignment> justify, align;
    std::optional<Color> foreground, background;
    std::optional<bool> absolute, hidden;
};

enum class PseudoClass { None, Hover, Pressed, Focus, Disabled };

struct StyleRule {
    std::optional<ElementType> type;
    std::string id;
    std::string class_name;
    PseudoClass pseudo = PseudoClass::None;
    Style style;
};

struct Element {
    ElementType type = ElementType::Panel;
    ElementIndex parent = no_element;
    std::string id;
    std::vector<std::string> classes;
    std::string text;
    std::string action;
    Style style;
    bool enabled = true;
};

struct Rect {
    float x = 0.0F, y = 0.0F, width = 0.0F, height = 0.0F;
    [[nodiscard]] bool contains(math::Vec2 point) const noexcept {
        return point.x >= x && point.y >= y && point.x < x + width && point.y < y + height;
    }
};

enum class EventType { PointerDown, PointerUp, PointerMove, Click, KeyDown, TextInput, Focus, Blur };
enum class EventPhase { Capture, Target, Bubble };

struct Event {
    EventType type;
    EventPhase phase;
    ElementIndex target;
    ElementIndex current;
    WindowEvent input;
    bool stopped = false;
    bool default_prevented = false;
};

struct NodeView {
    Rect bounds;
    Rect clip;
    Color foreground{1.0F, 1.0F, 1.0F, 1.0F};
    Color background{};
    float font_size = 16.0F;
    bool visible = true;
    bool enabled = true;
};

[[nodiscard]] STAR_UI_API std::expected<std::vector<StyleRule>, UiError> readStyleSheet(std::string_view source);
[[nodiscard]] STAR_UI_API std::expected<serialization::ArchiveDocument, UiError>
cookStyleSheet(std::string_view source);
[[nodiscard]] STAR_UI_API std::expected<std::vector<StyleRule>, UiError>
readStyleArchive(const serialization::ArchiveDocument &document);
[[nodiscard]] STAR_UI_API std::expected<std::vector<Element>, UiError>
readDocument(const serialization::ArchiveDocument &document);

class STAR_UI_API UIDocument {
  public:
    // Elements use depth-first preorder, with the root at index zero.
    [[nodiscard]] static std::expected<UIDocument, UiError> create(std::vector<Element> elements,
                                                                   std::vector<StyleRule> rules = {});
    ~UIDocument();
    UIDocument(UIDocument &&) noexcept;
    UIDocument &operator=(UIDocument &&) noexcept;

    [[nodiscard]] std::expected<void, UiError> layout(math::Vec2 size);
    [[nodiscard]] std::span<const Element> elements() const noexcept;
    [[nodiscard]] std::span<const NodeView> views() const noexcept;
    [[nodiscard]] ElementIndex find(std::string_view id) const noexcept;
    [[nodiscard]] ElementIndex focused() const noexcept;
    void setEnabled(ElementIndex index, bool enabled) noexcept;
    void setText(ElementIndex index, std::string text);

    using EventHandler = std::function<void(Event &)>;
    // Routes an input event and returns the element whose default action was activated, if any.
    ElementIndex dispatch(const WindowEvent &input, const EventHandler &handler = {});

  private:
    struct State;
    explicit UIDocument(std::unique_ptr<State> state);
    std::unique_ptr<State> m_state;
};

} // namespace star::ui
