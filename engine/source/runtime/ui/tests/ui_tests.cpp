#include "test_support.hpp"

#include "platform/input_codes.hpp"
#include "ui/ui_document.hpp"

#include <array>
#include <utility>

namespace {
using namespace star;
using namespace star::ui;

constexpr auto source = R"yaml(
Type: UIDocument
Version: 1
Properties:
  Root:
    Type: Panel
    Id: root
    Children:
      - Type: Button
        Id: first
        Class: [action]
        OnClick: Start
        Children:
          - {Type: Text, Text: Start}
      - {Type: Button, Id: second, Class: [action], OnClick: Settings}
)yaml";

constexpr auto sheet = R"uss(
:root { --panel: #204060; }
#root { width: 100%; height: 100%; align-items: center; gap: 10px; color: #ff0000; }
.action { width: 100px; height: 40px; background-color: var(--panel); }
.action:focus { background-color: #ffffff; }
.action:disabled { background-color: #000000; }
)uss";

auto document() {
    const auto archive = serialization::readYaml(source);
    STAR_CHECK(archive);
    auto elements = readDocument(*archive);
    auto rules = readStyleSheet(sheet);
    STAR_CHECK(elements && rules);
    auto result = UIDocument::create(std::move(*elements), std::move(*rules));
    STAR_CHECK(result && result->layout({300.0F, 200.0F}));
    return std::move(*result);
}

STAR_TEST(uiLayoutCascadesStylesAndInheritsTextColor) {
    const auto cooked = cookStyleSheet(sheet);
    STAR_CHECK(cooked);
    const auto binary = serialization::writeBinary(*cooked);
    STAR_CHECK(binary);
    const auto archive = serialization::readBinary(*binary);
    STAR_CHECK(archive);
    const auto rules = readStyleArchive(*archive);
    const auto original = readStyleSheet(sheet);
    STAR_CHECK(rules && original && rules->size() == 4 && rules->size() == original->size());
    STAR_CHECK((*rules)[1].style.background == (*original)[1].style.background);
    STAR_CHECK((*rules)[2].pseudo == PseudoClass::Focus && (*rules)[2].class_name == "action");
    auto malformed = *archive;
    malformed.version++;
    STAR_CHECK(!readStyleArchive(malformed));
    STAR_CHECK(!cookStyleSheet(".action { color: var(--missing); }"));
    auto doc = document();
    const auto first = doc.find("first");
    const auto second = doc.find("second");
    STAR_CHECK(doc.views()[first].bounds.x == 100.0F && doc.views()[second].bounds.y == 50.0F);
    const Color red{1.0F, 0.0F, 0.0F, 1.0F};
    STAR_CHECK(doc.views()[first + 1].foreground == red);
    STAR_CHECK(!readStyleSheet(".action { height: unknown; }"));
    STAR_CHECK(!readStyleSheet(".action { color: var(--missing); }"));
}

STAR_TEST(uiInputRoutesCaptureTargetAndBubbleAndHonorsCancellation) {
    auto doc = document();
    const auto first = doc.find("first");
    std::vector<std::pair<EventPhase, ElementIndex>> routed;
    const auto capture = [&](Event &event) {
        if (event.type == EventType::Click) {
            routed.emplace_back(event.phase, event.current);
            if (event.phase == EventPhase::Bubble) {
                event.default_prevented = true;
            }
        }
    };
    const WindowEvent down{.type = WindowEventType::MouseButtonDown, .code = 1, .x = 120.0F, .y = 10.0F};
    auto up = down;
    up.type = WindowEventType::MouseButtonUp;
    STAR_CHECK(doc.dispatch(down, capture) == no_element && doc.focused() == first);
    STAR_CHECK(doc.dispatch(up, capture) == no_element);
    const std::vector<std::pair<EventPhase, ElementIndex>> expected{
        {EventPhase::Capture, 0}, {EventPhase::Target, first}, {EventPhase::Bubble, 0}};
    STAR_CHECK(routed == expected);
    STAR_CHECK(doc.dispatch(up) == no_element);
    doc.dispatch(down);
    STAR_CHECK(doc.dispatch(up) == first);
}

STAR_TEST(uiNavigationWorksWithKeyboardAndGamepadAndSkipsDisabledElements) {
    auto doc = document();
    const auto first = doc.find("first");
    const auto second = doc.find("second");
    const auto tab = findKeyScancode("Tab");
    STAR_CHECK(tab);
    doc.dispatch({.type = WindowEventType::KeyDown, .code = *tab});
    STAR_CHECK(doc.focused() == first);
    doc.dispatch(
        {.type = WindowEventType::GamepadButtonDown, .code = static_cast<std::uint32_t>(GamepadButton::DpadDown)});
    STAR_CHECK(doc.focused() == second);
    const WindowEvent south{.type = WindowEventType::GamepadButtonDown,
                            .code = static_cast<std::uint32_t>(GamepadButton::South)};
    STAR_CHECK(doc.dispatch(south) == second);
    doc.setEnabled(second, false);
    STAR_CHECK(doc.layout({300.0F, 200.0F}));
    STAR_CHECK(doc.dispatch(south) == no_element);
    doc.dispatch({.type = WindowEventType::KeyDown, .code = *tab});
    STAR_CHECK(doc.focused() == first);
}

} // namespace
