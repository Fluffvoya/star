#include "level.hpp"

#include "../sample_content.hpp"
#include "../sample_input.hpp"
#include "../sample_render.hpp"
#if defined(STAR_PORTABLE_SAMPLES)
#include "../portable_surface.hpp"
#endif
#include "animation/animation_graph.hpp"
#include "animation/sprite_animation.hpp"
#include "asset/sprite_atlas_asset.hpp"
#include "core/guid.hpp"
#include "platform/platform.hpp"
#include "renderer/sprite_renderer.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <iostream>
#include <optional>
#include <sstream>
#include <string_view>
#include <thread>

namespace {

using namespace star;
using namespace star::sample;
using namespace star::sample::platformer;
using namespace star::renderer;

struct Options {
    std::string_view backend;
    std::filesystem::path level_path;
    std::filesystem::path profile_path = "platformer-bindings.yaml";
    bool validate = false;
    bool verify = false;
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
        if (argument == "--validation") {
            options.validate = true;
        } else if (argument == "--verify") {
            options.verify = true;
        } else if (argument.starts_with("--level=") && argument.size() > 8) {
            options.level_path = argument.substr(8);
        } else if (argument.starts_with("--bindings=") && argument.size() > 11) {
            options.profile_path = argument.substr(11);
        } else if (argument.starts_with("--frames=")) {
            const auto value = argument.substr(9);
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), options.frames);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || options.frames == 0) {
                throw std::runtime_error("Frame limit must be a positive integer");
            }
        } else {
            throw std::runtime_error("Usage: star-platformer [--level=path] [--bindings=path] "
                                     "[--d3d11|--vulkan|--d3d12] [--frames=N] [--validation] [--verify]");
        }
    }
    return options;
}

std::array<std::uint8_t, atlas_width * 8 * 4> makeAtlasPixels() {
    constexpr std::array<std::array<int, 3>, 4> palette{
        {{37, 85, 100}, {70, 155, 146}, {183, 150, 90}, {245, 210, 106}}};
    constexpr std::array<std::array<std::uint8_t, 8>, 3> player{{
        {{0x3c, 0x3c, 0x3c, 0x7e, 0x5a, 0x3c, 0x24, 0x24}},
        {{0x3c, 0x3c, 0x3c, 0x7e, 0x1c, 0x3c, 0x22, 0x60}},
        {{0x3c, 0x3c, 0x3c, 0x7e, 0x38, 0x3c, 0x44, 0x06}},
    }};
    std::array<std::uint8_t, atlas_width * 8 * 4> pixels{};
    for (std::size_t y = 0; y < 8; ++y) {
        for (std::size_t x = 0; x < atlas_width; ++x) {
            const auto tile = x / 8;
            const auto within_tile = x % 8;
            const bool border = y == 0 || y == 7 || within_tile == 0 || within_tile == 7;
            const auto index = (y * atlas_width + x) * 4;
            if (tile >= 4) {
                pixels[index] = y < 3 ? 255 : 238;
                pixels[index + 1] = y < 3 ? 210 : 117;
                pixels[index + 2] = 98;
                pixels[index + 3] = (player[tile - 4][y] & (1U << within_tile)) != 0 ? 255 : 0;
                continue;
            }
            for (std::size_t channel = 0; channel < 3; ++channel) {
                pixels[index + channel] = static_cast<std::uint8_t>(palette[tile][channel] * (border ? 3 : 5) / 5);
            }
            pixels[index + 3] = static_cast<std::uint8_t>(tile == 2 && (y < 4 || within_tile < 3) ? 0 : 255);
        }
    }
    return pixels;
}

SpriteAnimator loadPlayerAnimation(const SampleContent &assets) {
    const auto document = assets.document("player-animation.yaml");
    return require(SpriteAnimator::create(require(readSpriteAnimation(document), "Invalid player animation asset")),
                   "Cannot create player animator");
}

struct Viewport {
    float x;
    float y;
    float width;
    float height;
    float scale;
};

Viewport fitViewport(float width, float height, math::Vec2 view) {
    const float scale = std::min(width / view.x, height / view.y);
    const float rounded = scale >= 1.0F ? std::floor(scale) : scale;
    const float content_width = view.x * rounded;
    const float content_height = view.y * rounded;
    return {(width - content_width) * 0.5F, (height - content_height) * 0.5F, content_width, content_height, rounded};
}

#if defined(STAR_PORTABLE_SAMPLES)
class PortableSprites {
  public:
    PortableSprites(SDL_Renderer *renderer, int width, int height, const void *pixels) : m_renderer(renderer) {
        m_texture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, width, height));
        if (!m_texture || !SDL_UpdateTexture(m_texture.get(), nullptr, pixels, width * 4) ||
            !SDL_SetTextureScaleMode(m_texture.get(), SDL_SCALEMODE_NEAREST) ||
            !SDL_SetTextureBlendMode(m_texture.get(), SDL_BLENDMODE_BLEND)) {
            throw std::runtime_error(SDL_GetError());
        }
    }

    void draw(const renderer::SpriteMesh &mesh, float scale, math::Vec2 origin, math::Vec2 offset = {}) {
        std::vector<SDL_Vertex> vertices;
        vertices.reserve(mesh.vertices.size());
        for (const auto &vertex : mesh.vertices) {
            const auto &t = vertex.tint;
            vertices.push_back(
                {{origin.x + (vertex.position.x + offset.x) * scale, origin.y + (vertex.position.y + offset.y) * scale},
                 {t[0], t[1], t[2], t[3]},
                 {vertex.uv.x, vertex.uv.y}});
        }
        const std::vector<int> indices(mesh.indices.begin(), mesh.indices.end());
        if (!SDL_RenderGeometry(m_renderer, m_texture.get(), vertices.data(), static_cast<int>(vertices.size()),
                                indices.data(), static_cast<int>(indices.size()))) {
            throw std::runtime_error(SDL_GetError());
        }
    }

  private:
    SDL_Renderer *m_renderer;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> m_texture{nullptr, SDL_DestroyTexture};
};

using Painter = PortableSprites;
using Geometry = SpriteMesh;
#else
using Painter = SpriteRenderer;
using Geometry = SpriteGeometry;
#endif
using ChunkGeometry = std::vector<std::optional<Geometry>>;

void uploadTileChunk(Painter &renderer, const TileMap &map, ChunkGeometry &chunks, std::uint32_t x, std::uint32_t y) {
    const auto &mesh = *map.getChunkMesh(x, y);
    auto &geometry = chunks[static_cast<std::size_t>(y) * map.chunkColumns() + x];
    if (mesh.indices.empty()) {
        geometry.reset();
    } else {
#if defined(STAR_PORTABLE_SAMPLES)
        static_cast<void>(renderer);
        geometry = mesh;
#else
        geometry = require(renderer.upload(mesh), "Cannot upload a tile chunk");
#endif
    }
}

void editMap(Level &level, TileMap &map, Painter &renderer, ChunkGeometry &chunks, math::Vec2 pointer,
             const Window &window, char code) {
    const auto viewport =
        fitViewport(static_cast<float>(window.getWidth()), static_cast<float>(window.getHeight()), level.size());
    if (viewport.scale <= 0.0F || pointer.x < viewport.x || pointer.y < viewport.y ||
        pointer.x >= viewport.x + viewport.width || pointer.y >= viewport.y + viewport.height) {
        return;
    }
    const auto x = static_cast<std::uint32_t>((pointer.x - viewport.x) / viewport.scale);
    const auto y = static_cast<std::uint32_t>((pointer.y - viewport.y) / viewport.scale);
    if (y >= level.rows.size() || x >= level.rows[y].size()) {
        return;
    }
    auto &cell = level.rows[y][x];
    if (cell == 'P' || cell == 'G' || cell == code) {
        return;
    }
    if (!map.setTile(x, y, tileId(code))) {
        throw std::runtime_error("Cannot update the tile");
    }
    cell = code;
    require(map.rebuildDirty(), "Cannot rebuild the edited tile chunk");
    uploadTileChunk(renderer, map, chunks, x / TileMap::chunk_size, y / TileMap::chunk_size);
}

void verifyLevel(const Level &level, const SampleContent &assets) {
    auto animation = loadPlayerAnimation(assets);
    const auto first_step = require(animation.advance(std::chrono::milliseconds(75)), "Cannot sample player walk");
    if (animation.frame().region != "left" || first_step.events.size() != 1 ||
        animation.clip().frames[first_step.events.front()].event != "Footstep") {
        throw std::runtime_error("Player walk did not advance or report its footstep");
    }
    auto map = level.makeTileMap(0);
    require(map.rebuildDirty(), "Cannot prepare the level for verification");
    auto game = Game::create(level, map);
    auto bindings = SampleInput::read(assets.document("platformer-input.yaml"));
    auto &input = bindings.player;
    for (int step = 0; step < 35; ++step) {
        game.tick(0.0F, false);
    }
    if (!game.grounded()) {
        throw std::runtime_error("The scripted player did not land at the spawn");
    }
    input.update(std::array{WindowEvent{.type = WindowEventType::KeyDown, .code = SDL_SCANCODE_D}});
    const float movement = input.read("Gameplay", "Horizontal").value.x;
    for (float edge : std::array{7.0F, 12.0F, 17.0F, 22.0F, 27.0F}) {
        for (int step = 0; step < 60 && game.playerState().position.x < edge - 1.0F; ++step) {
            game.tick(movement, false);
        }
        const auto before = game.playerState().position;
        input.update(std::array{WindowEvent{.type = WindowEventType::KeyDown, .code = SDL_SCANCODE_SPACE}});
        game.tick(movement, input.read("Gameplay", "Jump").pressed);
        input.update(std::array{WindowEvent{.type = WindowEventType::KeyUp, .code = SDL_SCANCODE_SPACE}});
        for (int step = 0; step < 46; ++step) {
            game.tick(movement, false);
        }
        const auto after = game.playerState().position;
        if (after.x <= before.x + 1.0F || after.y <= before.y + 0.7F || !game.grounded()) {
            throw std::runtime_error("The scripted player did not land on the next platform");
        }
    }
    if (!game.reachedGoal()) {
        throw std::runtime_error("The scripted player did not reach the goal");
    }

    struct TemporaryLevel {
        std::filesystem::path path = std::filesystem::temp_directory_path() / (Guid::generate().toString() + ".map");
        ~TemporaryLevel() {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } file;
    level.save(file.path);
    auto changed = level;
    changed.rows.front().front() = 'o';
    changed.save(file.path);
    if (Level::load(file.path).rows != changed.rows) {
        throw std::runtime_error("Edited level did not survive a save and reload");
    }
    std::cout << "Scripted player reached the goal and the edited level round-tripped\n";
}

void run(Level level, const Options &options, const SampleContent &assets) {
    auto platform = require(PlatformContext::initialize(), "Platform initialization failed");
    const WindowDescriptor descriptor{
        .title = "Star Platformer | A/D Move, Space Jump, Tab Edit", .width = 1280, .height = 720, .gamepads = true};
#if defined(STAR_PORTABLE_SAMPLES)
    PortableSurface surface(descriptor, options.validate);
    const auto pixels = makeAtlasPixels();
    PortableSprites sprite_renderer(surface.renderer(), atlas_width, 8, pixels.data());
    constexpr std::uint32_t atlas = 0;
#else
    SampleSurface surface(descriptor, options.validate, options.backend);
    auto sprite_renderer = require(
        SpriteRenderer::create(
            surface.device(), surface.colorFormat(),
            assets.shader(surface.device().getCapabilities().supportsDxbc ? "sprite-vertex.dxbc" : "sprite-vertex.spv"),
            assets.shader(surface.device().getCapabilities().supportsDxbc ? "sprite-fragment.dxbc"
                                                                          : "sprite-fragment.spv")),
        "Cannot initialize the sprite renderer");
    const auto pixels = makeAtlasPixels();
    const auto atlas =
        require(sprite_renderer.addAtlas(atlas_width, 8, std::as_bytes(std::span(pixels))), "Cannot upload atlas");
#endif
    auto map = level.makeTileMap(atlas);
    require(map.rebuildDirty(), "Cannot build the tile map");
    ChunkGeometry chunks(static_cast<std::size_t>(map.chunkColumns()) * map.chunkRows());
    for (std::uint32_t y = 0; y < map.chunkRows(); ++y) {
        for (std::uint32_t x = 0; x < map.chunkColumns(); ++x) {
            uploadTileChunk(sprite_renderer, map, chunks, x, y);
        }
    }
    auto animation = loadPlayerAnimation(assets);
    auto animation_graph =
        require(AnimationGraphPlayer::create({{"Idle", "Walk"},
                                              0,
                                              {false},
                                              {{0, 1, 0.0F, false, {{0, AnimationComparison::Equal, true}}},
                                               {1, 0, 0.0F, false, {{0, AnimationComparison::Equal, false}}}}}),
                "Cannot create player animation graph");
    const auto player_atlas_id = *Guid::parse("7d08162dcf354d69ba6899ee927f9287");
    const SpriteAtlasAsset player_atlas{
        {{"platformer", *Guid::parse("b5009590cb7d46619d138bdf874cd19d"), atlas_width, 8}},
        {{"idle", {32, 0, 8, 8}}, {"left", {40, 0, 8, 8}}, {"right", {48, 0, 8, 8}}}};
    if (animation.clip().atlas != player_atlas_id) {
        throw std::runtime_error("Player animation references an unavailable atlas");
    }
    std::vector<Geometry> player_geometries;
    for (const auto &frame : animation.clip().frames) {
        const auto *region = findSpriteRegion(player_atlas, frame.region);
        if (region == nullptr) {
            throw std::runtime_error("Missing player sprite region: " + frame.region);
        }
        const auto &[x, y, width, height] = region->rect;
        const auto uv = require(atlasRegion(atlas_width, 8, {x, y, width, height}), "Invalid player atlas region");
        const Sprite player{{-0.30F, -0.36F}, {0.60F, 0.72F}, {uv, {1, 1, 1, 1}, atlas, 0}};
        const auto mesh = require(buildSpriteMesh(std::span(&player, 1)), "Cannot build the player sprite");
#if defined(STAR_PORTABLE_SAMPLES)
        player_geometries.push_back(mesh);
#else
        player_geometries.push_back(require(sprite_renderer.upload(mesh), "Cannot upload the player sprite"));
#endif
    }

    auto game = Game::create(level, map);
    auto bindings = SampleInput::read(assets.document("platformer-input.yaml"), options.profile_path);
    auto &player_input = bindings.player;
    auto *native = static_cast<SDL_Window *>(surface.window().getNativeHandle());
    std::optional<std::uint32_t> gamepad;
    bool editing = false;
    bool won = false;
    bool jump_queued = false;
    bool capturing_key = false;
    char brush = '#';
    double elapsed = 0.0;
    FrameClock clock;
    unsigned presented = 0;
    while (options.frames == 0 || presented < options.frames) {
        const auto events = surface.window().pollEvents();
        bool captured_key = false;
        if (surface.window().shouldClose()) {
            break;
        }
        for (const auto &event : events) {
            if (event.type == WindowEventType::GamepadAdded && !gamepad &&
                player_input.assignGamepad(event.device_id)) {
                gamepad = event.device_id;
            } else if (event.type == WindowEventType::GamepadRemoved && gamepad == event.device_id) {
                gamepad.reset();
            }
            if (event.type == WindowEventType::KeyDown && !event.repeat) {
                if (capturing_key) {
                    capturing_key = false;
                    captured_key = true;
                    if (event.code == SDL_SCANCODE_TAB || event.code == SDL_SCANCODE_F4 ||
                        event.code == SDL_SCANCODE_R) {
                        std::cerr << "That key is reserved by the sample\n";
                    } else if (event.code != SDL_SCANCODE_ESCAPE) {
                        try {
                            bindings.rebindJump(event.code);
                        } catch (const std::exception &error) {
                            std::cerr << error.what() << '\n';
                        }
                    }
                    SDL_SetWindowTitle(native, "Star Platformer | A/D Move, F4 Rebind Jump, Tab Edit");
                    continue;
                }
                if (event.code == SDL_SCANCODE_ESCAPE) {
                    return;
                }
                if (!editing && event.code == SDL_SCANCODE_F4) {
                    capturing_key = true;
                    SDL_SetWindowTitle(native, "Press the new Jump key | Esc Cancel");
                    continue;
                }
                if (event.code == SDL_SCANCODE_TAB) {
                    editing = !editing;
                    static_cast<void>(player_input.setEnabled("Gameplay", !editing));
                    elapsed = 0.0;
                    jump_queued = false;
                    won = false;
                    if (!editing) {
                        game = Game::create(level, map);
                    }
                    SDL_SetWindowTitle(
                        native, editing ? "Edit Tiles | 1-3 Brush, Click Paint, Right Click Erase, F5 Save, Tab Play"
                                        : "Star Platformer | A/D Move, Space Jump, Tab Edit");
                } else if (editing && event.code >= SDL_SCANCODE_1 && event.code <= SDL_SCANCODE_3) {
                    brush = std::array{'#', '=', 'o'}[event.code - SDL_SCANCODE_1];
                } else if (editing && event.code == SDL_SCANCODE_F5) {
                    try {
                        level.save("platformer-edited.map");
                        std::cout << "Saved platformer-edited.map\n";
                    } catch (const std::exception &error) {
                        std::cerr << error.what() << '\n';
                    }
                } else if (!editing && event.code == SDL_SCANCODE_R) {
                    game.resetPlayer();
                    won = false;
                    SDL_SetWindowTitle(native, "Star Platformer | A/D Move, Space Jump, Tab Edit");
                }
            }
            if (editing && event.type == WindowEventType::MouseButtonDown &&
                (event.code == SDL_BUTTON_LEFT || event.code == SDL_BUTTON_RIGHT)) {
                editMap(level, map, sprite_renderer, chunks, {event.x, event.y}, surface.window(),
                        event.code == SDL_BUTTON_LEFT ? brush : '.');
            }
        }
        const double frame_seconds = clock.tick();
        player_input.update(events, static_cast<float>(frame_seconds));
        const double delta = std::min(0.25, frame_seconds);
        if (!editing) {
            const bool walking = player_input.read("Gameplay", "Horizontal").value.x != 0.0F && game.grounded();
            require(animation_graph.setParameter(0, walking), "Cannot set player movement animation parameter");
            require(animation_graph.advance(static_cast<float>(delta)), "Cannot advance player animation graph");
            if (animation_graph.state() == 1) {
                require(animation.advance(std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::duration<double>(delta))),
                        "Cannot advance player animation");
            } else {
                animation.restart();
            }
            elapsed += delta;
            jump_queued |= !captured_key && player_input.read("Gameplay", "Jump").pressed;
            while (elapsed >= physics2d::PhysicsScene::fixed_step) {
                game.tick(player_input.read("Gameplay", "Horizontal").value.x, std::exchange(jump_queued, false));
                elapsed -= physics2d::PhysicsScene::fixed_step;
            }
            if (!won && game.reachedGoal()) {
                won = true;
                SDL_SetWindowTitle(native, "Goal Reached | R Restart, Tab Edit");
            }
        }

        const auto position = game.playerState().position;
#if defined(STAR_PORTABLE_SAMPLES)
        const bool rendered = surface.render([&](SDL_Renderer *, float width, float height) {
            const auto area = fitViewport(width, height, level.size());
            const math::Vec2 origin{area.x, area.y};
            for (const auto &chunk : chunks) {
                if (chunk) {
                    sprite_renderer.draw(*chunk, area.scale, origin);
                }
            }
            sprite_renderer.draw(player_geometries[animation.frameIndex()], area.scale, origin,
                                 {position.x, -position.y});
        });
#else
        const bool rendered = surface.render(
            [&](rhi::CommandList &commands, rhi::TextureHandle target, std::uint32_t width, std::uint32_t height) {
                commands.beginRenderPass({.color_target = target,
                                          .present_after = true,
                                          .clear_color = {0.027F, 0.047F, 0.085F, 1.0F},
                                          .debugName = "Platformer"});
                const auto area = fitViewport(static_cast<float>(width), static_cast<float>(height), level.size());
                commands.setViewport(area.x, area.y, area.width, area.height);
                const SpriteView view{{}, level.size()};
                for (const auto &chunk : chunks) {
                    if (chunk) {
                        require(sprite_renderer.draw(commands, *chunk, view), "Cannot draw tile chunk");
                    }
                }
                require(sprite_renderer.draw(commands, player_geometries[animation.frameIndex()], view,
                                             {position.x, -position.y}),
                        "Cannot draw player");
                commands.endRenderPass();
            });
#endif
        if (rendered) {
            ++presented;
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    }
#if defined(STAR_PORTABLE_SAMPLES)
    std::cout << "Presented " << presented << " platformer frames on " << surface.name() << std::endl;
#else
    require(surface.device().waitIdle(), "Cannot finish platformer graphics work");
    std::cout << "Presented " << presented << " platformer frames on " << surface.device().getDeviceName() << '\n';
#endif
}

} // namespace

int main(int argc, char **argv) {
    try {
        const SampleContent assets(std::filesystem::canonical(argv[0]).parent_path(), "star-platformer");
        const auto options = parseOptions(argc, argv);
        auto level = [&] {
            if (!options.level_path.empty()) {
#if defined(STAR_SHIPPING)
                throw std::runtime_error("External maps are only available in Development builds");
#else
                return Level::load(options.level_path);
#endif
            }
            std::istringstream stream(assets.text("platformer.map"));
            return Level::read(stream);
        }();
        if (options.verify) {
            verifyLevel(level, assets);
        } else {
            run(std::move(level), options, assets);
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
