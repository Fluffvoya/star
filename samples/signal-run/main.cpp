#include "../sample_render.hpp"
#include "animation/animation_graph.hpp"
#include "animation/skeletal_animation.hpp"
#include "platform/input_codes.hpp"
#include "platform/platform.hpp"
#include "renderer/sprite_renderer.hpp"
#include "ui/ui_text.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <set>
#include <thread>
#include <utility>

namespace {
using namespace star;
using namespace star::sample;
using namespace star::renderer;
using namespace star::ui;

enum class Screen : std::size_t { Main, Settings, Play };

constexpr std::array screens{"main.ui", "settings.ui", "hud.ui"};
constexpr std::array beacons{1.7F, 4.1F, 6.8F, 9.4F};
constexpr math::Vec2 reference_size{960.0F, 640.0F};

struct Options {
    std::filesystem::path font = STAR_SIGNAL_RUN_DEFAULT_FONT;
    std::filesystem::path cjk_font;
    unsigned frames = 0;
    bool verify = false;
    bool validation = false;
    bool demo = false;
};

Options parseOptions(int argc, char **argv) {
    Options result;
#ifdef _WIN32
    if (const auto *windows = std::getenv("WINDIR")) {
        const auto path = std::filesystem::path(windows) / "Fonts" / "msyh.ttc";
        if (std::filesystem::is_regular_file(path)) {
            result.cjk_font = path;
        }
    }
#endif
    for (int index = 1; index < argc; ++index) {
        const std::string_view option(argv[index]);
        if (option == "--verify") {
            result.verify = true;
        } else if (option == "--validation") {
            result.validation = true;
        } else if (option == "--demo") {
            result.demo = true;
        } else if (option.starts_with("--font=") && option.size() > 7) {
            result.font = option.substr(7);
        } else if (option.starts_with("--cjk-font=") && option.size() > 11) {
            result.cjk_font = option.substr(11);
        } else if (option.starts_with("--frames=")) {
            const auto text = option.substr(9);
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result.frames);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || result.frames == 0) {
                throw std::runtime_error("Invalid frame limit");
            }
        } else {
            throw std::runtime_error("Usage: star-signal-run [--frames=N] [--verify] [--demo] [--validation] "
                                     "[--font=path] [--cjk-font=path]");
        }
    }
    return result;
}

std::string read(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Cannot open " + path.string());
    }
    return {std::istreambuf_iterator<char>(file), {}};
}

auto archive(const std::filesystem::path &path) { return require(serialization::readYaml(read(path)), "Invalid YAML"); }

auto loadSkeleton(const std::filesystem::path &path) {
    const auto bytes = read(path);
    return require(Skeleton::load(std::as_bytes(std::span(bytes))), "Cannot load runner skeleton");
}

auto loadClip(const std::filesystem::path &path) {
    const auto bytes = read(path);
    return require(AnimationClip::load(std::as_bytes(std::span(bytes))), "Cannot load runner clip");
}

void loadFace(FontAtlas &atlas, const std::filesystem::path &path) {
    const auto bytes = read(path);
    require(atlas.addFont(std::as_bytes(std::span(bytes))), "Cannot open UI font");
}

AnimationGraphPlayer runnerGraph() {
    using enum AnimationComparison;
    return require(AnimationGraphPlayer::create(
                       {{"Idle", "Walk"},
                        0,
                        {false},
                        {{0, 1, 0.14F, true, {{0, Equal, true}}}, {1, 0, 0.14F, true, {{0, Equal, false}}}}}),
                   "Cannot create runner animation graph");
}

struct Runner {
    explicit Runner(const std::filesystem::path &path)
        : rig(loadSkeleton(path / "runner.ssk")), clips{loadClip(path / "idle.san"), loadClip(path / "walk.san")},
          player(rig), graph(runnerGraph()) {}

    void tick(float seconds, float direction, float speed) {
        require(graph.setParameter(0, direction != 0.0F), "Cannot set runner movement");
        const auto states = require(graph.advance(seconds * speed), "Cannot update runner animation");
        const auto &walk = states[1];
        if (direction != 0.0F && walk.weight > 0.0F) {
            const auto root = require(player.rootTranslation(clips[1], 0, walk.previous_time, walk.time, true),
                                      "Cannot extract runner root translation");
            x = std::clamp(x + direction * root.x * walk.weight, 0.0F, 11.0F);
            facing = direction;
            if (!require(collectAnimationEvents(footsteps, clips[1].duration(), walk.previous_time, walk.time, true),
                         "Cannot collect runner animation events")
                     .empty()) {
                ++steps;
            }
        }
        std::array<SkeletalLayer, 2> layers{};
        for (std::size_t index = 0; index < layers.size(); ++index) {
            layers[index] = {&clips[index],
                             static_cast<float>(std::fmod(states[index].time, clips[index].duration())),
                             states[index].weight,
                             {}};
        }
        pose = require(player.sample(layers), "Cannot sample runner pose");
    }

    void reset() {
        x = 0.0F;
        facing = 1.0F;
        steps = 0;
        graph = runnerGraph();
    }

    Skeleton rig;
    std::array<AnimationClip, 2> clips;
    SkeletalPlayer player;
    AnimationGraphPlayer graph;
    std::span<const math::Mat4> pose;
    std::array<AnimationEvent, 2> footsteps{AnimationEvent{0.25, "Step"}, AnimationEvent{0.75, "Step"}};
    float x = 0.0F;
    float facing = 1.0F;
    unsigned steps = 0;
};

class Showcase {
  public:
    Showcase(const std::filesystem::path &path, const Options &options)
        : fonts(require(FontAtlas::create(), "Cannot create font atlas")), runner(path), m_path(path),
          m_has_cjk(!options.cjk_font.empty()) {
        loadFace(fonts, options.font);
        if (m_has_cjk) {
            loadFace(fonts, options.cjk_font);
        }
        reload();
    }

    [[nodiscard]] const StringTable &strings() const { return m_tables[m_chinese ? 1 : 0]; }
    [[nodiscard]] const StringTable &english() const { return m_tables.front(); }
    [[nodiscard]] UIDocument &document() { return m_documents[static_cast<std::size_t>(screen)]; }
    [[nodiscard]] std::size_t score() const { return static_cast<std::size_t>(std::ranges::count(collected, true)); }
    [[nodiscard]] bool hasCjk() const { return m_has_cjk; }

    void reload() {
        const auto rules = require(readStyleSheet(read(m_path / "screens.uss")), "Invalid showcase stylesheet");
        std::vector<UIDocument> documents;
        for (const auto *name : screens) {
            auto elements = require(readDocument(archive(m_path / name)), "Invalid showcase UI file");
            documents.push_back(require(UIDocument::create(std::move(elements), rules), "Cannot create showcase UI"));
        }
        std::array tables{require(readStringTable(archive(m_path / "en.yaml")), "Invalid English strings"),
                          require(readStringTable(archive(m_path / "zh-cn.yaml")), "Invalid Chinese strings")};
        documents[static_cast<std::size_t>(Screen::Settings)].setEnabled(
            documents[static_cast<std::size_t>(Screen::Settings)].find("language"), m_has_cjk);
        m_documents = std::move(documents);
        m_tables = std::move(tables);
    }

    void layout(math::Vec2 size) {
        auto &doc = document();
        if (screen == Screen::Play) {
            doc.setText(doc.find("score"), std::string(localize("@score", strings(), &english())) + " " +
                                               std::to_string(score()) + " / " + std::to_string(beacons.size()));
            doc.setText(doc.find("help"), score() == beacons.size() ? "@complete" : "@controls");
        } else if (screen == Screen::Settings) {
            doc.setText(doc.find("motion"), m_slow ? "@motion_slow" : "@motion_normal");
        }
        require(doc.layout(size), "Cannot lay out showcase UI");
    }

    void handle(const WindowEvent &input, math::Vec2 size) {
        if (input.type == WindowEventType::FocusLost || input.type == WindowEventType::GamepadRemoved) {
            m_held.clear();
            m_left_pad = m_right_pad = false;
        }
        if (input.type == WindowEventType::KeyDown && !input.repeat && findKeyScancode("F5") == input.code) {
            try {
                reload();
            } catch (const std::exception &failure) {
                std::cerr << "UI reload failed: " << failure.what() << '\n';
            }
            return;
        }
        if (input.type == WindowEventType::KeyDown && !input.repeat && findKeyScancode("Escape") == input.code) {
            action(screen == Screen::Main ? "Quit" : "Menu");
            return;
        }
        if (input.type == WindowEventType::KeyDown) {
            m_held.insert(input.code);
        } else if (input.type == WindowEventType::KeyUp) {
            m_held.erase(input.code);
        } else if (input.type == WindowEventType::GamepadButtonDown || input.type == WindowEventType::GamepadButtonUp) {
            const bool down = input.type == WindowEventType::GamepadButtonDown;
            if (input.code == static_cast<std::uint32_t>(GamepadButton::DpadLeft)) {
                m_left_pad = down;
            } else if (input.code == static_cast<std::uint32_t>(GamepadButton::DpadRight)) {
                m_right_pad = down;
            }
        }
        layout(size);
        const auto activated = document().dispatch(input);
        if (activated != no_element) {
            const auto command = document().elements()[activated].action;
            action(command);
        }
    }

    void action(std::string_view value) {
        if (value == "Start") {
            screen = Screen::Play;
            runner.reset();
            collected.fill(false);
        } else if (value == "Settings") {
            screen = Screen::Settings;
        } else if (value == "Menu") {
            screen = Screen::Main;
        } else if (value == "Language" && m_has_cjk) {
            m_chinese = !m_chinese;
        } else if (value == "Motion") {
            m_slow = !m_slow;
        } else if (value == "Quit") {
            quit = true;
        }
    }

    void tick(float seconds, bool demo = false) {
        const auto held = [&](std::string_view key) {
            const auto code = findKeyScancode(key);
            return code && m_held.contains(*code);
        };
        const bool left = held("A") || held("Left") || m_left_pad;
        const bool right = held("D") || held("Right") || m_right_pad || demo;
        const float direction = screen == Screen::Play ? static_cast<float>(right) - static_cast<float>(left) : 0.0F;
        const float previous = runner.x;
        runner.tick(seconds, direction, m_slow ? 0.6F : 1.0F);
        if (screen == Screen::Play) {
            for (std::size_t index = 0; index < beacons.size(); ++index) {
                const auto location = beacons[index];
                collected[index] |= location >= std::min(previous, runner.x) - 0.18F &&
                                    location <= std::max(previous, runner.x) + 0.18F;
            }
        }
    }

    FontAtlas fonts;
    Runner runner;
    std::array<bool, beacons.size()> collected{};
    Screen screen = Screen::Main;
    bool quit = false;

  private:
    std::filesystem::path m_path;
    std::vector<UIDocument> m_documents;
    std::array<StringTable, 2> m_tables;
    std::set<std::uint32_t> m_held;
    bool m_has_cjk;
    bool m_chinese = false;
    bool m_slow = false;
    bool m_left_pad = false;
    bool m_right_pad = false;
};

class FrameMesh {
  public:
    explicit FrameMesh(const FontAtlas &atlas)
        : m_atlas_scale{1.0F / static_cast<float>(atlas.width()), 1.0F / static_cast<float>(atlas.height())} {}

    void rect(Rect bounds, Color color, Rect region = {0.5F, 0.5F, 0.0F, 0.0F}) {
        quad({{{bounds.x, bounds.y},
               {bounds.x + bounds.width, bounds.y},
               {bounds.x + bounds.width, bounds.y + bounds.height},
               {bounds.x, bounds.y + bounds.height}}},
             color, region);
    }

    void bone(math::Vec2 a, math::Vec2 b, float width, Color color) {
        const auto line = b - a;
        const auto side = math::normalize(math::Vec2{-line.y, line.x}) * (width * 0.5F);
        quad({a - side, b - side, b + side, a + side}, color, {0.5F, 0.5F, 0, 0});
    }

    SpriteMesh finish(std::uint32_t texture) {
        m_mesh.draws.push_back({texture, 0, 0, static_cast<std::uint32_t>(m_mesh.indices.size())});
        return std::move(m_mesh);
    }

  private:
    void quad(const std::array<math::Vec2, 4> &positions, Color color, Rect region) {
        const math::Vec2 lo{region.x * m_atlas_scale.x, region.y * m_atlas_scale.y};
        const math::Vec2 hi{(region.x + region.width) * m_atlas_scale.x, (region.y + region.height) * m_atlas_scale.y};
        const std::array<math::Vec2, 4> uv{{lo, {hi.x, lo.y}, hi, {lo.x, hi.y}}};
        const auto base = static_cast<std::uint32_t>(m_mesh.vertices.size());
        for (std::size_t index = 0; index < positions.size(); ++index) {
            m_mesh.vertices.push_back({positions[index], uv[index], color});
        }
        for (const auto index : {0U, 1U, 2U, 0U, 2U, 3U}) {
            m_mesh.indices.push_back(base + index);
        }
    }

    math::Vec2 m_atlas_scale;
    SpriteMesh m_mesh;
};

void world(FrameMesh &mesh, const Showcase &game, math::Vec2 size) {
    const float ground = size.y * 0.75F;
    const float height = size.y * 0.18F;
    const float unit = size.x * 0.075F;
    const auto worldX = [&](float x) { return size.x * 0.09F + x * unit; };
    mesh.rect({0, ground, size.x, size.y - ground}, {0.052F, 0.10F, 0.17F, 1.0F});
    mesh.rect({0, ground, size.x, 3}, {0.16F, 0.31F, 0.39F, 1.0F});
    for (std::size_t index = 0; index < beacons.size(); ++index) {
        const auto x = worldX(beacons[index]);
        mesh.rect({x - 3, ground - 36, 6, 36}, {0.18F, 0.33F, 0.40F, 1});
        mesh.rect({x - 9, ground - 50, 18, 18},
                  game.collected[index] ? Color{0.20F, 0.37F, 0.41F, 1} : Color{0.32F, 0.88F, 0.76F, 1});
    }
    const auto &runner = game.runner;
    if (runner.pose.empty()) {
        return;
    }
    const auto origin = runner.pose.front().columns[3];
    const auto project = [&](std::size_t joint) {
        const auto point = runner.pose[joint].columns[3];
        return math::Vec2{worldX(runner.x) + (point.x - origin.x) * height * runner.facing,
                          ground - 0.61F * height - point.y * height};
    };
    for (std::size_t index = 1; index < runner.pose.size(); ++index) {
        const auto parent = static_cast<std::size_t>(runner.rig.jointParent(index));
        const auto joint = runner.rig.jointName(index);
        const Color shade = joint.starts_with("back") ? Color{0.25F, 0.52F, 0.66F, 1} : Color{0.44F, 0.79F, 0.92F, 1};
        mesh.bone(project(parent), project(index), height * (joint == "torso" ? 0.17F : 0.075F), shade);
        const auto point = project(index);
        const float radius = height * (joint == "head" ? 0.114F : 0.034F);
        mesh.rect({point.x - radius, point.y - radius, radius * 2, radius * 2},
                  joint == "head" ? Color{1.0F, 0.79F, 0.31F, 1} : Color{0.63F, 0.87F, 0.94F, 1});
    }
}

void verify(Showcase &game) {
    const auto pad = [&](GamepadButton button) {
        game.handle({.type = WindowEventType::GamepadButtonDown, .code = static_cast<std::uint32_t>(button)},
                    reference_size);
    };
    pad(GamepadButton::DpadDown);
    pad(GamepadButton::DpadDown);
    pad(GamepadButton::South);
    if (game.screen != Screen::Settings) {
        throw std::runtime_error("Gamepad did not enter settings");
    }
    if (game.hasCjk()) {
        pad(GamepadButton::DpadDown);
        pad(GamepadButton::South);
        if (game.strings().language != "zh-CN") {
            throw std::runtime_error("Language action did not select Chinese");
        }
        game.layout(reference_size);
        require(buildDrawList(game.document(), game.fonts, &game.strings(), &game.english()),
                "Cannot draw CJK settings");
    }
    const auto key = [&](WindowEventType type, std::string_view name) {
        game.handle({.type = type, .code = findKeyScancode(name).value()}, reference_size);
    };
    key(WindowEventType::KeyDown, "Escape");
    game.layout(reference_size);
    auto &main = game.document();
    const auto button = main.views()[main.find("start")].bounds;
    WindowEvent pointer{.type = WindowEventType::MouseButtonDown, .code = 1, .x = button.x + 12, .y = button.y + 8};
    game.handle(pointer, reference_size);
    pointer.type = WindowEventType::MouseButtonUp;
    game.handle(pointer, reference_size);
    if (game.screen != Screen::Play) {
        throw std::runtime_error("Mouse did not start the game");
    }
    key(WindowEventType::KeyDown, "D");
    for (int tick = 0; tick < 300; ++tick) {
        game.tick(1.0F / 60.0F);
    }
    key(WindowEventType::KeyUp, "D");
    game.layout(reference_size);
    if (game.score() != beacons.size() || game.runner.steps < 4 ||
        game.runner.pose.size() != game.runner.rig.jointCount()) {
        throw std::runtime_error("Runner did not animate and collect all beacons");
    }
    require(buildDrawList(game.document(), game.fonts, &game.strings(), &game.english()),
            "Cannot render HUD draw list");
    std::cout << "Verified main menu, settings, runner animation, root motion, events and HUD in "
              << game.strings().language << '\n';
}

void run(Showcase &game, const std::filesystem::path &assets, const Options &options) {
    auto platform = require(PlatformContext::initialize(), "Platform initialization failed");
    SampleSurface surface(
        {.title = "Star Engine | Signal Run", .width = 960, .height = 640, .vulkan = true, .gamepads = true},
        options.validation);
    const auto vertex = loadShader(assets / "sprite-vertex.spv");
    const auto fragment = loadShader(assets / "ui-msdf.spv");
    std::optional<SpriteRenderer> renderer;
    std::uint64_t atlas_revision = 0;
    std::uint32_t texture = 0;
    FrameClock clock;
    unsigned presented = 0;
    while (!game.quit && !surface.window().shouldClose() && (options.frames == 0 || presented < options.frames)) {
        const auto events = surface.window().pollEvents();
        const math::Vec2 size{static_cast<float>(surface.window().getWidth()),
                              static_cast<float>(surface.window().getHeight())};
        if (size.x <= 0 || size.y <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            continue;
        }
        for (const auto &event : events) {
            game.handle(event, size);
        }
        if (options.demo) {
            switch (presented) {
            case 15:
                game.action("Settings");
                break;
            case 30:
                game.action("Language");
                break;
            case 45:
                game.action("Menu");
                break;
            case 60:
                game.action("Start");
                break;
            default:
                break;
            }
        }
        game.tick(options.demo ? 1.0F / 60.0F : static_cast<float>(std::min(clock.tick(), 0.05)), options.demo);
        game.layout(size);
        const auto quads = require(buildDrawList(game.document(), game.fonts, &game.strings(), &game.english()),
                                   "Cannot prepare showcase draw list");
        if (atlas_revision != game.fonts.revision()) {
            require(surface.device().waitIdle(), "Cannot replace the UI atlas");
            auto next = require(SpriteRenderer::create(surface.device(), surface.colorFormat(), vertex, fragment,
                                                       rhi::FilterMode::Linear),
                                "Cannot create the UI renderer");
            texture = require(next.addAtlas(game.fonts.width(), game.fonts.height(), game.fonts.rgba()),
                              "Cannot upload the UI atlas");
            renderer = std::move(next);
            atlas_revision = game.fonts.revision();
        }
        FrameMesh mesh(game.fonts);
        world(mesh, game, size);
        for (const auto &quad : quads) {
            mesh.rect(quad.bounds, quad.color, quad.atlas_pixels);
        }
        const auto geometry = require(renderer->upload(mesh.finish(texture)), "Cannot upload showcase geometry");
        if (surface.render(
                [&](rhi::CommandList &commands, rhi::TextureHandle target, std::uint32_t width, std::uint32_t height) {
                    commands.beginRenderPass({.color_target = target,
                                              .present_after = true,
                                              .clear_color = {0.026F, 0.054F, 0.099F, 1.0F},
                                              .debugName = "Signal Run"});
                    commands.setViewport(0, 0, static_cast<float>(width), static_cast<float>(height));
                    require(renderer->draw(commands, geometry, {{}, size}), "Cannot draw the showcase");
                    commands.endRenderPass();
                })) {
            ++presented;
        }
    }
    require(surface.device().waitIdle(), "Cannot finish showcase render");
    std::cout << "Presented " << presented << " frames on " << surface.device().getDeviceName()
              << ", beacons=" << game.score() << ", language=" << game.strings().language << '\n';
}
} // namespace

int main(int argc, char **argv) {
    try {
        const auto options = parseOptions(argc, argv);
        const auto assets = std::filesystem::canonical(argv[0]).parent_path() / "signal-run";
        Showcase game(assets, options);
        if (options.verify) {
            verify(game);
        } else {
            run(game, assets, options);
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
