#include "test_support.hpp"

#include "core/guid.hpp"
#include "input/input_actions.hpp"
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

STAR_TEST(inputAppliesHoldAndMultiTapWithFrameTime) {
    auto input = PlayerInput::create({{"Gameplay",
                                      true,
                                      {{"Hold", ActionType::Button, {{jump_key}}, {.hold_seconds = 0.25F}},
                                       {"Tap", ActionType::Button, {{jump_key}}, {.tap_count = 2}}}}});
    STAR_CHECK(input);
    constexpr WindowEvent down{.type = WindowEventType::KeyDown, .code = jump_key.code};
    constexpr WindowEvent up{.type = WindowEventType::KeyUp, .code = jump_key.code};
    constexpr std::array tap{down, up};
    const auto hold = [&] { return input->read("Gameplay", "Hold"); };
    const auto multi_tap = [&] { return input->read("Gameplay", "Tap"); };

    input->update(tap, 1.0F);
    STAR_CHECK(!hold().pressed && !multi_tap().pressed);
    input->update(std::array{down}, 0.5F);
    STAR_CHECK(!hold().held && !multi_tap().held);
    input->update({}, 0.125F);
    STAR_CHECK(!hold().held);
    input->update({}, 0.125F);
    STAR_CHECK(hold().pressed && hold().held && hold().value.x == 1.0F);
    input->update(std::array{up}, 0.125F);
    STAR_CHECK(hold().released && hold().value.x == 0.0F);

    input->update(tap, 0.5F);
    STAR_CHECK(!multi_tap().pressed);
    input->update(tap, 0.25F);
    STAR_CHECK(multi_tap().pressed && multi_tap().released && !multi_tap().held);
    input->update(tap, 0.25F);
    input->update(std::array{WindowEvent{.type = WindowEventType::FocusLost}}, 0.01F);
    input->update(tap, 0.01F);
    STAR_CHECK(!multi_tap().pressed);
}

STAR_TEST(inputSmoothsAxisValuesAndClearsThemWhenTheMapIsDisabled) {
    Action move{"Move", ActionType::Axis1D, {{move_right_key}}, {.smoothing_seconds = 0.25F}};
    auto input = PlayerInput::create({{"Gameplay", true, {move}}});
    STAR_CHECK(input);
    constexpr WindowEvent down{.type = WindowEventType::KeyDown, .code = move_right_key.code};
    constexpr WindowEvent up{.type = WindowEventType::KeyUp, .code = move_right_key.code};
    const auto read = [&] { return input->read("Gameplay", "Move"); };
    input->update(std::array{down}, 0.125F);
    STAR_CHECK(read().pressed && std::abs(read().value.x - 0.393469F) < 0.00001F);
    input->update({}, 0.125F);
    STAR_CHECK(!read().pressed && std::abs(read().value.x - 0.632121F) < 0.00001F);
    input->update(std::array{up}, 0.125F);
    STAR_CHECK(read().released && std::abs(read().value.x - 0.383400F) < 0.00001F);
    STAR_CHECK(input->setEnabled("Gameplay", false));
    input->update({}, 0.0F);
    STAR_CHECK(read().value.x == 0.0F);

    move.modifiers.hold_seconds = 0.2F;
    STAR_CHECK(!PlayerInput::create({{"Gameplay", true, {move}}}));
}

constexpr std::string_view input_asset = R"yaml(
Type: InputActions
Version: 1
Properties:
  Maps:
    - Name: Gameplay
      Actions:
        - Name: Jump
          Type: Button
          Bindings:
            - Id: Gamepad
              Control: GamepadButton:south
            - Id: Primary
              Control: Key:Space
)yaml";

STAR_TEST(inputAssetsLoadNamedControlsAndValidateBindings) {
    const auto document = star::serialization::readYaml(input_asset);
    STAR_CHECK(document);
    const auto bytes = star::serialization::writeBinary(*document);
    STAR_CHECK(bytes);
    const auto loaded = star::serialization::readBinary(*bytes).and_then(InputActions::readArchive);
    STAR_CHECK(loaded && loaded->createPlayer());
    auto unknown = *document;
    unknown.fields["Unknown"] = {std::string("value")};
    const auto rejected = InputActions::readArchive(unknown);
    STAR_CHECK(!rejected && rejected.error().path == "/Unknown");
    const auto actions = InputActions::readYaml(input_asset);
    STAR_CHECK(actions);
    auto input = actions->createPlayer();
    STAR_CHECK(input);
    input->update(std::array{WindowEvent{.type = WindowEventType::KeyDown, .code = jump_key.code}});
    STAR_CHECK(input->read("Gameplay", "Jump").pressed);

    std::string unsupported(input_asset);
    unsupported.replace(unsupported.find("Version: 1"), 10, "Version: 2");
    STAR_CHECK(!InputActions::readYaml(unsupported));
    std::string invalid(input_asset);
    invalid.replace(invalid.find("Key:Space"), 9, "Key:UnknownPhysicalKey");
    STAR_CHECK(!InputActions::readYaml(invalid));
    std::string duplicates(input_asset);
    duplicates.replace(duplicates.find("Id: Primary"), 11, "Id: Gamepad");
    STAR_CHECK(!InputActions::readYaml(duplicates));
}

STAR_TEST(inputAssetsLoadOptionalActionModifiers) {
    std::string source(input_asset);
    const auto offset = source.find("          Bindings:");
    source.insert(offset, "          Modifiers:\n            TapCount: 2\n            TapWindowSeconds: 0.2\n");
    const auto actions = InputActions::readYaml(source);
    STAR_CHECK(actions);
    auto input = actions->createPlayer();
    STAR_CHECK(input);
    const std::array tap{WindowEvent{.type = WindowEventType::KeyDown, .code = jump_key.code},
                         WindowEvent{.type = WindowEventType::KeyUp, .code = jump_key.code}};
    input->update(tap, 0.0F);
    STAR_CHECK(!input->read("Gameplay", "Jump").pressed);
    input->update(tap, 0.25F);
    STAR_CHECK(!input->read("Gameplay", "Jump").pressed);
    input->update(tap, 0.125F);
    STAR_CHECK(input->read("Gameplay", "Jump").pressed);
    source.insert(offset + std::string_view("          Modifiers:\n").size(), "            HoldSeconds: 0.5\n");
    STAR_CHECK(!InputActions::readYaml(source));
}

STAR_TEST(inputProfilesRoundTripAndTargetTheStableBindingId) {
    struct ProfileFile {
        std::filesystem::path path =
            std::filesystem::temp_directory_path() / (star::Guid::generate().toString() + ".yaml");
        ~ProfileFile() {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } file;
    constexpr Control new_key{ControlType::Key, 4};
    const BindingOverride override{"Gameplay", "Jump", "Primary", new_key};
    const std::array profile{override};
    STAR_CHECK(saveBindingOverrides(file.path, profile));
    const auto loaded = loadBindingOverrides(file.path);
    STAR_CHECK(loaded && loaded->size() == 1 && loaded->front() == override);

    const auto actions = InputActions::readYaml(input_asset);
    STAR_CHECK(actions);
    auto player = actions->createPlayer(*loaded);
    auto defaults = actions->createPlayer();
    STAR_CHECK(player && defaults);
    const std::array events{WindowEvent{.type = WindowEventType::KeyDown, .code = new_key.code}};
    player->update(events);
    defaults->update(events);
    STAR_CHECK(player->read("Gameplay", "Jump").pressed);
    STAR_CHECK(!defaults->read("Gameplay", "Jump").held);

    const std::array duplicates{override, override};
    STAR_CHECK(!saveBindingOverrides(file.path, duplicates));
    const auto unchanged = loadBindingOverrides(file.path);
    STAR_CHECK(unchanged && *unchanged == *loaded);
    const std::array missing{BindingOverride{"Gameplay", "Jump", "Removed", new_key}};
    STAR_CHECK(!actions->createPlayer(missing));
    STAR_CHECK(saveBindingOverrides(file.path, {}));
    const auto cleared = loadBindingOverrides(file.path);
    STAR_CHECK(cleared && cleared->empty());
}

} // namespace
