#include "box_painter.hpp"

#include "../sample_input.hpp"
#include "../sample_render.hpp"
#if defined(STAR_PORTABLE_SAMPLES)
#include "../portable_surface.hpp"
#endif
#include "audio/audio_engine.hpp"
#include "core/guid.hpp"
#include "physics/physics_scene_3d.hpp"
#include "platform/platform.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <iostream>
#include <optional>
#include <string_view>
#include <thread>

namespace {

using namespace star;
using namespace star::sample;
using namespace star::sample::push_boxes;

constexpr std::array<Box, 5> level{{{{0, -0.30F, 0}, {9, 0.30F, 4}, {}, {0.15F, 0.29F, 0.33F}},
                                    {{0, 0.45F, -3.8F}, {9, 0.45F, 0.2F}, {}, {0.26F, 0.45F, 0.48F}},
                                    {{0, 0.45F, 3.8F}, {9, 0.45F, 0.2F}, {}, {0.26F, 0.45F, 0.48F}},
                                    {{8.8F, 0.55F, 0}, {0.2F, 0.55F, 3.6F}, {}, {0.26F, 0.45F, 0.48F}},
                                    {{1.0F, 0.12F, -2.3F}, {1.2F, 0.12F, 0.8F}, {}, {0.34F, 0.53F, 0.54F}}}};
constexpr math::Vec3 crate_start{-1.0F, 0.55F, 0.0F};
constexpr float goal_x = 4.0F;

struct Options {
    std::string_view backend;
    std::filesystem::path profile_path = "push-boxes-bindings.yaml";
    bool verify = false;
    bool demo = false;
    bool validation = false;
    unsigned frames = 0;
};

Options parseOptions(int argc, char **argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--d3d11" || argument == "--vulkan" || argument == "--d3d12") {
#if defined(STAR_PORTABLE_SAMPLES)
            throw std::runtime_error("Native RHI selection requires STAR_PORTABLE_SAMPLES=OFF");
#else
            if (!options.backend.empty())
                throw std::runtime_error("Select only one RHI");
            options.backend = argument;
            continue;
#endif
        }
        if (argument == "--verify") {
            options.verify = true;
        } else if (argument == "--demo") {
            options.demo = true;
        } else if (argument == "--validation") {
            options.validation = true;
        } else if (argument.starts_with("--bindings=") && argument.size() > 11) {
            options.profile_path = argument.substr(11);
        } else if (argument.starts_with("--frames=")) {
            const auto value = argument.substr(9);
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), options.frames);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || options.frames == 0) {
                throw std::runtime_error("Frame limit must be a positive integer");
            }
        } else {
            throw std::runtime_error("Usage: star-push-boxes [--bindings=path] [--verify] [--demo] [--validation] "
                                     "[--d3d11|--vulkan|--d3d12] [--frames=N]");
        }
    }
    return options;
}

class ImpactSound {
  public:
    ImpactSound() {
        constexpr std::uint32_t frames = audio::AudioEngine::sample_rate / 5;
        std::ofstream stream(path, std::ios::binary);
        const auto writeNumber = [&stream](std::uint32_t value, int bytes) {
            for (int byte = 0; byte < bytes; ++byte) {
                stream.put(static_cast<char>((value >> (byte * 8)) & 0xff));
            }
        };
        stream.write("RIFF", 4);
        writeNumber(36 + frames * 2, 4);
        stream.write("WAVEfmt ", 8);
        writeNumber(16, 4);
        writeNumber(1, 2);
        writeNumber(1, 2);
        writeNumber(audio::AudioEngine::sample_rate, 4);
        writeNumber(audio::AudioEngine::sample_rate * 2, 4);
        writeNumber(2, 2);
        writeNumber(16, 2);
        stream.write("data", 4);
        writeNumber(frames * 2, 4);
        for (std::uint32_t index = 0; index < frames; ++index) {
            const float time = static_cast<float>(index) / static_cast<float>(audio::AudioEngine::sample_rate);
            const float wave = std::sin(time * 620.0F) + 0.28F * std::sin(time * 1780.0F);
            const auto sample = static_cast<std::int16_t>(12000.0F * wave * std::exp(-28.0F * time));
            writeNumber(static_cast<std::uint16_t>(sample), 2);
        }
        stream.close();
        if (!stream) {
            std::error_code error;
            std::filesystem::remove(path, error);
            throw std::runtime_error("Cannot generate the crate sound");
        }
    }

    ~ImpactSound() {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("star-impact-" + Guid::generate().toString() + ".wav");
};

struct Game {
    physics3d::PhysicsScene world;
    physics3d::BodyHandle crate;
    physics3d::CharacterHandle player;
    float sound_cooldown = 0.0F;
    float audio_peak = 0.0F;
    unsigned effects = 0;
    math::Vec3 dust_origin{};

    // The next impact cannot occur until this burst has expired.
    void appendDust(std::vector<Box> &boxes) const {
        const float t = 0.55F - sound_cooldown;
        if (!effects || t >= 0.4F) {
            return;
        }
        const float radius = 0.045F * (1.0F - t / 0.4F);
        for (float side : {-1.0F, 1.0F}) {
            for (float speed : {-0.8F, -0.3F, 0.4F, 0.9F}) {
                const math::Vec3 offset{speed * t, 0.06F + t * (1.9F - 4.5F * t), side * (0.52F + 0.7F * t)};
                boxes.push_back({dust_origin + offset, {radius, radius, radius}, {}, {0.86F, 0.72F, 0.52F}});
            }
        }
    }

    static Game create() {
        auto world = require(physics3d::PhysicsScene::create(), "Cannot create the 3D physics world");
        for (const auto &obstacle : level) {
            physics3d::BodyDescriptor descriptor;
            descriptor.collider = physics3d::BoxCollider{obstacle.half_size};
            descriptor.position = obstacle.position;
            require(world.createBody(descriptor), "Cannot create a level collider");
        }
        physics3d::BodyDescriptor descriptor;
        descriptor.motion = physics3d::MotionType::Dynamic;
        descriptor.position = crate_start;
        descriptor.mass = 8.0F;
        const auto crate = require(world.createBody(descriptor), "Cannot create the crate");
        physics3d::CharacterDescriptor walker;
        walker.position = {-4.0F, 0.12F, 0.0F};
        walker.push_strength = 450.0F;
        const auto player = require(world.createCharacter(walker), "Cannot create the character");
        return {std::move(world), crate, player};
    }

    physics3d::BodyState crateState() const { return world.readBody(crate).value(); }
    physics3d::CharacterState playerState() const { return world.readCharacter(player).value(); }

    void tick(math::Vec2 movement, bool jump, audio::AudioEngine &audio_engine, const ImpactSound &sound,
              bool offline) {
        constexpr float step = physics3d::PhysicsScene::fixed_step;
        if (!world.moveCharacter(player, movement * 3.0F, jump ? 5.0F : 0.0F)) {
            throw std::runtime_error("Cannot update the character movement");
        }
        require(world.step(), "Cannot step the 3D world");
        const auto crate_state = crateState();
        const auto player_state = playerState();
        const math::Vec3 relative = crate_state.position - player_state.position;
        const bool close = math::length(relative) < 1.65F;
        const float speed = math::length({crate_state.velocity.x, 0.0F, crate_state.velocity.z});
        sound_cooldown = std::max(0.0F, sound_cooldown - step);
        if (!audio_engine.setListener(player_state.position + math::Vec3{0, 1.3F, 0}, {1, 0, 0}, {0, 1, 0})) {
            throw std::runtime_error("Cannot update the level listener");
        }
        if (close && speed > 0.25F && sound_cooldown == 0.0F && movement != math::Vec2{}) {
            audio::VoiceSettings settings;
            settings.spatial = true;
            settings.gain = 0.45F;
            settings.position = crate_state.position;
            require(audio_engine.play(sound.path, settings), "Cannot play the crate sound");
            dust_origin = crate_state.position - math::Vec3{0, 0.5F, 0};
            sound_cooldown = 0.55F;
            ++effects;
        }
        if (offline) {
            std::array<float, (audio::AudioEngine::sample_rate / 60) * audio::AudioEngine::channel_count> samples{};
            require(audio_engine.mix(samples), "Cannot mix the crate sound");
            for (float sample : samples) {
                audio_peak = std::max(audio_peak, std::abs(sample));
            }
        }
        audio_engine.collectFinished();
    }
};

void verify(const ImpactSound &sound, const SampleContent &assets) {
    auto audio_engine = require(audio::AudioEngine::create(audio::OutputMode::Offline), "Cannot open offline mixer");
    auto game = Game::create();
    auto bindings = SampleInput::read(assets.document("push-boxes-input.yaml"));
    auto &input = bindings.player;
    for (int step = 0; step < 25; ++step) {
        game.tick({}, false, audio_engine, sound, true);
    }
    input.update(std::array{WindowEvent{.type = WindowEventType::KeyDown, .code = SDL_SCANCODE_D}});
    std::vector<Box> particles;
    for (int step = 0; step < 240 && game.crateState().position.x < goal_x; ++step) {
        game.tick(input.read("Gameplay", "Move").value, false, audio_engine, sound, true);
        if (particles.empty())
            game.appendDust(particles);
    }
    if (particles.size() != 8)
        throw std::runtime_error("Expected one CPU dust burst");
    if (game.playerState().position.x < 1.0F || game.crateState().position.x < goal_x || game.effects == 0 ||
        game.audio_peak <= 0.01F) {
        throw std::runtime_error("The scripted character did not push the crate to the goal with audible PCM");
    }
    std::cout << "Scripted character moved the crate to x=" << game.crateState().position.x << ", played "
              << game.effects << " spatial effects, PCM peak " << game.audio_peak << '\n';
}

void run(const Options &options, const SampleContent &assets, const ImpactSound &sound) {
    auto platform = require(PlatformContext::initialize(), "Platform initialization failed");
#if defined(STAR_PORTABLE_SAMPLES)
    PortableSurface surface(
        {.title = "Star Push Boxes | WASD Move, Space Jump, R Reset", .width = 1280, .height = 720, .gamepads = true},
        options.validation);
#else
    SampleSurface surface({.title = "Star Push Boxes | WASD Move, Space Jump, R Reset",
                           .width = 1280,
                           .height = 720,
                           .vulkan = true,
                           .gamepads = true},
                          options.validation, options.backend);
    BoxPainter painter(surface.device(), surface.colorFormat(), assets);
#endif
    auto output = audio::AudioEngine::create();
    const bool offline = !output && output.error() == audio::AudioError::DeviceUnavailable;
    if (offline) {
        output = audio::AudioEngine::create(audio::OutputMode::Offline);
    }
    auto audio_engine = require(std::move(output), "Audio initialization failed");
    std::cout << (offline ? "No output device. Using offline mixing.\n" : "Default audio device started\n");
    auto game = Game::create();
    auto bindings = SampleInput::read(assets.document("push-boxes-input.yaml"), options.profile_path);
    auto &input = bindings.player;
    auto *native = static_cast<SDL_Window *>(surface.window().getNativeHandle());
    std::optional<std::uint32_t> gamepad;
    FrameClock clock;
    double elapsed = 0.0;
    bool jump_queued = false;
    bool won = false;
    std::vector<Box> boxes;
    boxes.reserve(level.size() + 4 + 8);
    unsigned presented = 0;
    while (options.frames == 0 || presented < options.frames) {
        const auto events = surface.window().pollEvents();
        if (surface.window().shouldClose()) {
            break;
        }
        for (const auto &event : events) {
            if (event.type == WindowEventType::GamepadAdded && !gamepad && input.assignGamepad(event.device_id)) {
                gamepad = event.device_id;
            } else if (event.type == WindowEventType::GamepadRemoved && gamepad == event.device_id) {
                gamepad.reset();
            } else if (event.type == WindowEventType::KeyDown && !event.repeat) {
                if (event.code == SDL_SCANCODE_ESCAPE) {
                    return;
                }
                if (event.code == SDL_SCANCODE_R) {
                    game = Game::create();
                    won = false;
                    SDL_SetWindowTitle(native, "Star Push Boxes | WASD Move, Space Jump, R Reset");
                }
            }
        }
        const double frame_seconds = clock.tick();
        input.update(events, static_cast<float>(frame_seconds));
        const double delta = std::min(0.25, frame_seconds);
        elapsed += options.demo ? physics3d::PhysicsScene::fixed_step : delta;
        jump_queued |= input.read("Gameplay", "Jump").pressed;
        while (elapsed >= physics3d::PhysicsScene::fixed_step) {
            const auto movement =
                options.demo ? (won ? math::Vec2{} : math::Vec2{1.0F, 0.0F}) : input.read("Gameplay", "Move").value;
            game.tick(movement, std::exchange(jump_queued, false), audio_engine, sound, offline);
            elapsed -= physics3d::PhysicsScene::fixed_step;
            if (!won && game.crateState().position.x >= goal_x) {
                won = true;
                SDL_SetWindowTitle(native, "Crate Delivered | R Restart");
            }
        }

        const auto player = game.playerState().position;
        const auto crate = game.crateState();
        boxes.assign(level.begin(), level.end());
        game.appendDust(boxes);
        boxes.push_back({{goal_x + 0.5F, 0.01F, 0.0F}, {0.55F, 0.01F, 1.25F}, {}, {0.23F, 0.66F, 0.39F}});
        boxes.push_back({crate.position, {0.5F, 0.5F, 0.5F}, crate.rotation, {0.93F, 0.50F, 0.20F}});
        boxes.push_back({player + math::Vec3{0, 0.63F, 0}, {0.30F, 0.60F, 0.25F}, {}, {0.21F, 0.76F, 0.79F}});
        boxes.push_back({player + math::Vec3{0, 1.41F, 0}, {0.24F, 0.24F, 0.24F}, {}, {0.69F, 0.93F, 0.90F}});
#if defined(STAR_PORTABLE_SAMPLES)
        const bool rendered = surface.render([&](SDL_Renderer *renderer, float width, float height) {
            renderBoxes(renderer, width, height, {player.x + 1.3F, 0.4F, player.z}, boxes);
        });
#else
        const bool rendered = surface.render(
            [&](rhi::CommandList &commands, rhi::TextureHandle target, std::uint32_t width, std::uint32_t height) {
                painter.render(commands, target, width, height, {player.x + 1.3F, 0.4F, player.z}, boxes);
            });
#endif
        if (rendered) {
            ++presented;
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    }
#if defined(STAR_PORTABLE_SAMPLES)
    const auto backend = surface.name();
#else
    require(surface.device().waitIdle(), "Cannot finish level graphics work");
    const auto backend = surface.device().getDeviceName();
#endif
    std::cout << "Presented " << presented << " frames on " << backend << ", played " << game.effects
              << " effects, crate x=" << game.crateState().position.x << '\n';
    if (options.demo && (!won || game.effects == 0)) {
        throw std::runtime_error("The presentation run did not finish the crate delivery");
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        const auto options = parseOptions(argc, argv);
        const SampleContent assets(std::filesystem::canonical(argv[0]).parent_path(), "star-push-boxes");
        const ImpactSound sound;
        if (options.verify) {
            verify(sound, assets);
        } else {
            run(options, assets, sound);
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
