#include "test_support.hpp"

#include "input/player_input.hpp"

#include <array>
#include <cmath>
#include <limits>

namespace {

using star::WindowEvent;
using star::WindowEventType;
using namespace star::input;

constexpr Control jump_key{ControlType::Key, 44};
constexpr Control move_right_key{ControlType::Key, 7};
constexpr Control move_up_key{ControlType::Key, 26};
constexpr Control mouse_button{ControlType::MouseButton, 1};

STAR_TEST(inputReportsShortTapsAndIgnoresRepeatAfterFocusLoss) {
    auto input = PlayerInput::create({{"Gameplay", true, {{"Jump", ActionType::Button, {{jump_key}}}}}});
    STAR_CHECK(input.has_value());

    input->update(std::array{WindowEvent{.type = WindowEventType::KeyDown, .code = jump_key.code},
                             WindowEvent{.type = WindowEventType::KeyUp, .code = jump_key.code}});
    auto jump = input->read("Gameplay", "Jump");
    STAR_CHECK(jump.pressed && jump.released && !jump.held);

    input->update(std::array{WindowEvent{.type = WindowEventType::KeyDown, .code = jump_key.code}});
    jump = input->read("Gameplay", "Jump");
    STAR_CHECK(jump.pressed && !jump.released && jump.held);

    input->update(std::array{WindowEvent{.type = WindowEventType::FocusLost},
                             WindowEvent{.type = WindowEventType::KeyDown, .code = jump_key.code, .repeat = true}});
    jump = input->read("Gameplay", "Jump");
    STAR_CHECK(!jump.pressed && jump.released && !jump.held);
    input->update({});
    STAR_CHECK(!input->read("Gameplay", "Jump").released);
}

STAR_TEST(inputComposesAxesAndConsumesBindingsInMapOrder) {
    auto input = PlayerInput::create({
        {"Menu", false, {{"Accept", ActionType::Button, {{move_right_key}}}}},
        {"Gameplay",
         true,
         {{"Move", ActionType::Axis2D, {{move_right_key}, {move_up_key, {0.0F, 1.0F}}}},
          {"Strafe", ActionType::Axis1D, {{move_right_key, {-0.5F, 1.0F}}}}}},
    });
    STAR_CHECK(input.has_value());
    input->update(std::array{WindowEvent{.type = WindowEventType::KeyDown, .code = move_right_key.code},
                             WindowEvent{.type = WindowEventType::KeyDown, .code = move_up_key.code}});
    auto move = input->read("Gameplay", "Move");
    STAR_CHECK(std::abs(move.value.x - 0.707107F) < 0.00001F);
    STAR_CHECK(move.value.x == move.value.y);
    auto strafe = input->read("Gameplay", "Strafe");
    STAR_CHECK(strafe.value.x == -0.5F && strafe.value.y == 0.0F);

    STAR_CHECK(input->setEnabled("Menu", true));
    input->update({});
    STAR_CHECK(input->read("Menu", "Accept").pressed);
    STAR_CHECK(input->read("Gameplay", "Strafe").released);
    move = input->read("Gameplay", "Move");
    STAR_CHECK(move.held && move.value.x == 0.0F && move.value.y == 1.0F);
}

STAR_TEST(inputValidatesDefinitionsAndRebindsOnlyTheTargetPlayer) {
    ActionMap gameplay{"Gameplay", true, {{"Jump", ActionType::Button, {{jump_key}}}}};
    STAR_CHECK(!PlayerInput::create({gameplay, gameplay}));
    auto invalid = gameplay;
    invalid.actions.front().bindings.front().contribution.x = std::numeric_limits<float>::quiet_NaN();
    STAR_CHECK(!PlayerInput::create({invalid}));

    auto first = PlayerInput::create({gameplay});
    auto second = PlayerInput::create({gameplay});
    STAR_CHECK(first && second);
    STAR_CHECK(!first->rebind("Gameplay", "Jump", 1, mouse_button));
    STAR_CHECK(first->rebind("Gameplay", "Jump", 0, mouse_button));
    const std::array events{WindowEvent{.type = WindowEventType::MouseButtonDown, .code = mouse_button.code}};
    first->update(events);
    second->update(events);
    STAR_CHECK(first->read("Gameplay", "Jump").pressed);
    STAR_CHECK(!second->read("Gameplay", "Jump").held);
    STAR_CHECK(!first->read("Unknown", "Jump").held);
}

STAR_TEST(inputUsesAssignedGamepadsAndClearsDisconnectedControls) {
    constexpr auto south = Control::gamepadButton(star::GamepadButton::South);
    constexpr auto left_x = Control::gamepadAxis(star::GamepadAxis::LeftX);
    const ActionMap gameplay{"Gameplay",
                             true,
                             {{"Jump", ActionType::Button, {{jump_key}, {south}}},
                              {"Move", ActionType::Axis1D, {{left_x, {-1.0F, 0.0F}, 0.25F}}}}};
    auto first = PlayerInput::create({gameplay});
    auto second = PlayerInput::create({gameplay});
    STAR_CHECK(first && second);
    second->setDesktopEnabled(false);
    STAR_CHECK(!first->assignGamepad(0));
    STAR_CHECK(first->assignGamepad(10));
    STAR_CHECK(second->assignGamepad(20));

    const std::array events{
        WindowEvent{.type = WindowEventType::GamepadButtonDown, .code = south.code, .device_id = 20},
        WindowEvent{.type = WindowEventType::GamepadAxisMotion, .code = left_x.code, .x = 0.625F, .device_id = 10},
        WindowEvent{.type = WindowEventType::GamepadAxisMotion, .code = left_x.code, .x = -0.2F, .device_id = 20},
        WindowEvent{.type = WindowEventType::KeyDown, .code = jump_key.code},
        WindowEvent{.type = WindowEventType::FocusLost}};
    first->update(events);
    second->update(events);
    STAR_CHECK(first->read("Gameplay", "Move").value.x == -0.5F);
    STAR_CHECK(!first->read("Gameplay", "Jump").held);
    STAR_CHECK(!second->read("Gameplay", "Move").held);
    STAR_CHECK(second->read("Gameplay", "Jump").pressed);

    first->unassignGamepad(10);
    first->update({});
    STAR_CHECK(first->read("Gameplay", "Move").released);
    second->update(std::array{WindowEvent{.type = WindowEventType::GamepadRemoved, .device_id = 20}, events[0]});
    STAR_CHECK(second->read("Gameplay", "Jump").released);
    STAR_CHECK(!second->read("Gameplay", "Jump").held);
}

} // namespace
