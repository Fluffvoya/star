#include "test_support.hpp"

#include "asset/asset_manager.hpp"
#include "asset/audio_clip_asset.hpp"
#include "asset/tilemap_asset.hpp"
#include "scene/camera_2d.hpp"
#include "scene/scene_archive.hpp"
#include "scene/sprite_scene.hpp"
#include "scene/sprite_snapshot.hpp"
#include "scene/static_render_snapshot.hpp"
#include "scene/world.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>

namespace {

void mountTilemap(star::AssetManager &assets, const std::filesystem::path &folder, star::Guid id,
                  star::TilemapAsset map, const star::TilesetAsset &palette) {
    using namespace star;
    const auto palette_id = Guid::generate();
    map.tileset = palette_id.toString() + ".tileset";
    const auto a = writeTilemap(map).and_then(serialization::writeBinary);
    const auto b = writeTileset(palette).and_then(serialization::writeBinary);
    STAR_CHECK(a && b);
    const std::array inputs{PakInputAsset{id, "Tilemap", *a, {}}, PakInputAsset{palette_id, "Tileset", *b, {}}};
    const auto pak = writePak(inputs);
    STAR_CHECK(pak);
    const auto path = folder / "map.pak";
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(pak->data()),
                                              static_cast<std::streamsize>(pak->size()));
    auto archive = PakArchive::open(path);
    STAR_CHECK(archive && assets.mountPak(std::move(*archive)));
}

STAR_TEST(sceneNameLookupRequiresAnExactUniqueMatch) {
    using namespace star;
    World world;
    auto &scene = **world.createScene();
    const Scene &view = scene;
    const auto first = scene.createObject("Player").value();
    STAR_CHECK(view.findObjectByName("Player") == scene.findObject(first));
    STAR_CHECK(!view.findObjectByName("player") && view.findObjectsByName("Missing").empty());
    const auto second = scene.createObject("Player").value();
    STAR_CHECK(!scene.findObjectByName("Player"));
    const auto matches = view.findObjectsByName("Player");
    STAR_CHECK(matches.size() == 2 && matches[0] != matches[1]);
    scene.findObject(second)->setName("Other");
    STAR_CHECK(scene.findObjectByName("Player") == scene.findObject(first));
    STAR_CHECK(scene.queueDestroy(first) && scene.commitCommands());
    STAR_CHECK(!scene.findObjectByName("Player") && scene.findObjectByName("Other") == scene.findObject(second));
}

STAR_TEST(scenePersistsPhysicalAndAudioComponents) {
    using namespace star;
    World world;
    auto scene = world.createScene();
    STAR_CHECK(scene);
    auto object = (*scene)->createObject("Moving source");
    STAR_CHECK(object);
    const Guid identity = (*scene)->findObject(*object)->getGuid();
    const RigidBody2D body{.motion = RigidBodyMotion::Dynamic, .density = 2.0F, .fixed_rotation = true};
    const CircleCollider2D collider{0.25F, {0.1F, 0.2F}};
    const AudioSource source{.clip = Guid::generate(), .gain = 0.5F, .spatial = true, .loop = true};
    const AudioListener listener{false};
    STAR_CHECK((*scene)->queueAddComponent(*object, componentTypeId<RigidBody2D>(), &body));
    STAR_CHECK((*scene)->queueAddComponent(*object, componentTypeId<CircleCollider2D>(), &collider));
    STAR_CHECK((*scene)->queueAddComponent(*object, componentTypeId<AudioSource>(), &source));
    STAR_CHECK((*scene)->queueAddComponent(*object, componentTypeId<AudioListener>(), &listener));
    const auto prop = (*scene)->createObject("3D prop");
    STAR_CHECK(prop);
    const auto prop_guid = (*scene)->findObject(*prop)->getGuid();
    const RigidBody3D rigid_body{.motion = RigidBodyMotion::Dynamic, .mass = 4.0F, .continuous = true};
    const ConvexCollider3D convex{Guid::generate()};
    STAR_CHECK((*scene)->queueAddComponent(*prop, componentTypeId<RigidBody3D>(), &rigid_body));
    STAR_CHECK((*scene)->queueAddComponent(*prop, componentTypeId<ConvexCollider3D>(), &convex));
    STAR_CHECK((*scene)->commitCommands());
    const auto saved = saveSceneYaml(**scene);
    STAR_CHECK(saved);
    const auto loaded = loadSceneYaml(world, *saved, serialization::LoadPolicy::Strict);
    STAR_CHECK(loaded);
    const auto *restored = loaded->scene->findObject(identity);
    STAR_CHECK(restored);
    const auto *read_body = restored->tryGetComponent<RigidBody2D>();
    const auto *read_collider = restored->tryGetComponent<CircleCollider2D>();
    const auto *read_source = restored->tryGetComponent<AudioSource>();
    const auto *read_listener = restored->tryGetComponent<AudioListener>();
    STAR_CHECK(read_body && *read_body == body && read_collider && *read_collider == collider);
    STAR_CHECK(read_source && read_source->clip == source.clip && read_source->gain == 0.5F && read_source->loop);
    STAR_CHECK(read_listener && !read_listener->enabled);
    const auto *restored_prop = loaded->scene->findObject(prop_guid);
    STAR_CHECK(restored_prop);
    const auto *read_rigid_body = restored_prop->tryGetComponent<RigidBody3D>();
    const auto *read_convex = restored_prop->tryGetComponent<ConvexCollider3D>();
    STAR_CHECK(read_rigid_body && *read_rigid_body == rigid_body && read_convex && *read_convex == convex);
}

STAR_TEST(sceneResolvesAndPersistsThePixelPerfectCamera2D) {
    using namespace star;
    World world;
    auto scene = world.createScene();
    STAR_CHECK(scene);
    const auto object = (*scene)->createObject("Camera");
    STAR_CHECK(object);
    const Guid identity = (*scene)->findObject(*object)->getGuid();
    const Camera2D camera{10.0F, -100.0F, 100.0F};
    const PixelPerfectCamera2D pixel_perfect{320U, 180U, 16.0F, true};
    STAR_CHECK((*scene)->queueAddComponent(*object, componentTypeId<Camera2D>(), &camera));
    STAR_CHECK((*scene)->queueAddComponent(*object, componentTypeId<PixelPerfectCamera2D>(), &pixel_perfect));
    STAR_CHECK((*scene)->commitCommands());

    const auto *read_camera = (*scene)->findComponent<Camera2D>(*object);
    const auto *read_pixel_perfect = (*scene)->findComponent<PixelPerfectCamera2D>(*object);
    STAR_CHECK(read_camera && *read_camera == camera && read_pixel_perfect && *read_pixel_perfect == pixel_perfect);
    const auto view = resolveCamera2DView(*read_camera, read_pixel_perfect, 1920U, 1080U);
    STAR_CHECK(view && view->scale == 6.0F && view->target_width == 320U);
    STAR_CHECK(std::abs(view->orthographic_height - 180.0F / 16.0F) < 1e-5F && view->letterbox == 0.0F);
    // Without the companion component the camera falls back to its own vertical extent.
    const auto plain = resolveCamera2DView(camera, nullptr, 1920U, 1080U);
    STAR_CHECK(plain && plain->orthographic_height == 10.0F && plain->scale == 1.0F);
    STAR_CHECK(plain->target_width == 1920U && plain->orthographic_width > 17.7F);

    const auto saved = saveSceneYaml(**scene);
    STAR_CHECK(saved);
    const auto loaded = loadSceneYaml(world, *saved, serialization::LoadPolicy::Strict);
    STAR_CHECK(loaded);
    const auto *restored = loaded->scene->findObject(identity);
    STAR_CHECK(restored);
    const auto *stored_camera = restored->tryGetComponent<Camera2D>();
    const auto *stored_pixel_perfect = restored->tryGetComponent<PixelPerfectCamera2D>();
    STAR_CHECK(stored_camera && *stored_camera == camera);
    STAR_CHECK(stored_pixel_perfect && *stored_pixel_perfect == pixel_perfect);
}

STAR_TEST(sceneBuildsSpritesFromAtlasRegionsAndPersistsTheRenderer) {
    using namespace star;
    const Guid atlas_guid = Guid::generate();
    SpriteAtlasAsset atlas;
    atlas.pages.push_back({"main", Guid::generate(), 256, 128});
    atlas.regions.push_back({"hero", {0, 0, 32, 48}, {0.5F, 0.0F}});
    atlas.regions.push_back({"coin", {32, 0, 16, 16}});

    World world;
    auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    const auto hero = scene.createObject("Hero");
    const auto coin = scene.createObject("Coin");
    const auto direct = scene.createObject("Direct UV");
    const auto inactive = scene.createObject("Inactive atlas sprite");
    STAR_CHECK(hero && coin && direct && inactive);
    scene.findComponent<Transform>(*hero)->position = {2.0F, 1.0F, 0.0F};
    scene.findComponent<Transform>(*coin)->position = {-1.0F, 4.0F, 0.0F};
    const SpriteRenderer2D hero_renderer{.atlas = atlas_guid,
                                         .region = "hero",
                                         .tint = {1.0F, 1.0F, 1.0F, 0.5F},
                                         .pixels_per_unit = 16.0F,
                                         .layer = 2,
                                         .order = 1};
    const SpriteRenderer2D coin_renderer{.atlas = atlas_guid, .region = "coin", .pixels_per_unit = 16.0F, .layer = 1};
    const SpriteRenderer2D direct_renderer{.atlas = Guid::generate(), .region = {}};
    const SpriteRenderer2D inactive_renderer{.atlas = Guid::generate(), .region = "missing"};
    STAR_CHECK(scene.queueAddComponent(*hero, componentTypeId<SpriteRenderer2D>(), &hero_renderer));
    STAR_CHECK(scene.queueAddComponent(*coin, componentTypeId<SpriteRenderer2D>(), &coin_renderer));
    STAR_CHECK(scene.queueAddComponent(*direct, componentTypeId<SpriteRenderer2D>(), &direct_renderer));
    STAR_CHECK(scene.queueAddComponent(*inactive, componentTypeId<SpriteRenderer2D>(), &inactive_renderer));
    STAR_CHECK(scene.commitCommands());
    scene.findObject(*inactive)->setActive(false);

    const auto saved = saveSceneYaml(scene);
    STAR_CHECK(saved);
    const auto loaded = loadSceneYaml(world, *saved, serialization::LoadPolicy::Strict);
    STAR_CHECK(loaded);
    const auto *restored_hero = loaded->scene->findObject(scene.findObject(*hero)->getGuid());
    STAR_CHECK(restored_hero);
    const auto *stored_renderer = restored_hero->tryGetComponent<SpriteRenderer2D>();
    STAR_CHECK(stored_renderer && *stored_renderer == hero_renderer);

    STAR_CHECK(world.beginPlay());
    STAR_CHECK(world.tick(0.0F));
    const auto direct_sprites = buildSpriteScene(scene);
    STAR_CHECK(direct_sprites && direct_sprites->sprites.size() == 1);
    STAR_CHECK(direct_sprites->sprites.front().atlas == direct_renderer.atlas);
    const std::array<std::uint32_t, 1> page_textures{7U};
    const std::array bindings{SpriteAtlasBinding{atlas_guid, &atlas, page_textures}};
    const auto sprites = buildAtlasSpriteScene(scene, bindings);
    STAR_CHECK(sprites);
    STAR_CHECK(sprites->size() == 2);
    // The hero keeps its bottom centre pivot, so the origin sits on the bottom edge of a 2x3 sprite.
    const auto &first = (*sprites)[0];
    STAR_CHECK(first.position.x == 1.0F && first.position.y == 1.0F);
    STAR_CHECK(first.size.x == 2.0F && first.size.y == 3.0F);
    STAR_CHECK(first.layer == 2 && first.order == 1 && first.style.texture == 7U);
    STAR_CHECK(first.style.tint[3] == 0.5F && first.style.uv.maximum.x == 32.0F / 256.0F);
    // The coin takes its authored 16 pixel size at the default centred pivot.
    const auto &second = (*sprites)[1];
    STAR_CHECK(second.position.x == -1.5F && second.position.y == 3.5F);
    STAR_CHECK(second.size.x == 1.0F && second.size.y == 1.0F && second.layer == 1);
    STAR_CHECK(second.style.uv.minimum.x == 32.0F / 256.0F);

    const std::array empty_bindings{SpriteAtlasBinding{Guid::generate(), &atlas, page_textures}};
    const auto missing_atlas = buildAtlasSpriteScene(scene, empty_bindings);
    STAR_CHECK(!missing_atlas && missing_atlas.error().code == SpriteSceneErrorCode::MissingAtlas);
    const std::array no_textures{SpriteAtlasBinding{atlas_guid, &atlas, {}}};
    const auto missing_page = buildAtlasSpriteScene(scene, no_textures);
    STAR_CHECK(!missing_page && missing_page.error().code == SpriteSceneErrorCode::MissingPageTexture);

    auto renamed = atlas;
    renamed.regions[0].name = "other";
    const std::array renamed_bindings{SpriteAtlasBinding{atlas_guid, &renamed, page_textures}};
    const auto missing_region = buildAtlasSpriteScene(scene, renamed_bindings);
    STAR_CHECK(!missing_region && missing_region.error().code == SpriteSceneErrorCode::MissingRegion);
    STAR_CHECK(missing_region.error().region == "hero" && missing_region.error().atlas == atlas_guid);
    STAR_CHECK(world.endPlay());
}

STAR_TEST(worldAudioPlaysComponentsAndStopsOnUnload) {
    using namespace star;
    constexpr std::array<std::uint8_t, 44> header{
        'R', 'I', 'F',  'F',  36, 32, 0, 0,    'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16,  0,   0, 0,  1, 0,
        1,   0,   0x80, 0xbb, 0,  0,  0, 0x77, 1,   0,   2,   0,   16,  0,   'd', 'a', 't', 'a', 0, 32, 0, 0,
    };
    std::vector<std::byte> source_bytes(reinterpret_cast<const std::byte *>(header.data()),
                                        reinterpret_cast<const std::byte *>(header.data()) + header.size());
    for (int index = 0; index < 4096; ++index) {
        source_bytes.push_back(std::byte{0});
        source_bytes.push_back(std::byte{static_cast<unsigned char>(index % 48 < 24 ? 0x18 : 0xe8)});
    }
    const auto clip_asset = readAudioClipSource(source_bytes);
    STAR_CHECK(clip_asset && clip_asset->format == AudioClipFormat::Wav && clip_asset->channels == 1 &&
               clip_asset->sample_rate == audio::AudioEngine::sample_rate);
    const auto clip_file = writeAudioClipAsset(*clip_asset);
    STAR_CHECK(clip_file);
    struct ClipFile {
        std::filesystem::path path = std::filesystem::temp_directory_path() / (Guid::generate().toString() + ".stau");
        ~ClipFile() {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } baked;
    {
        std::ofstream output(baked.path, std::ios::binary);
        output.write(reinterpret_cast<const char *>(clip_file->data()),
                     static_cast<std::streamsize>(clip_file->size()));
        STAR_CHECK(output.good());
    }

    const Guid clip_guid = Guid::generate();
    AssetManager assets;
    STAR_CHECK(assets.registerAsset<AudioClipAsset>(clip_guid, baked.path));
    World world;
    world.setAssetManager(&assets);
    STAR_CHECK(world.enableAudio(audio::OutputMode::Offline));
    const auto scene = world.createScene();
    STAR_CHECK(scene);
    const auto source_handle = (*scene)->createObject("Emitter");
    const auto listener_handle = (*scene)->createObject("Listener");
    STAR_CHECK(source_handle && listener_handle);
    const AudioSource source{.clip = clip_guid,
                             .play_on_start = true,
                             .spatial = true,
                             .stream = true,
                             .loop = true,
                             .bus = AudioOutputBus::Music};
    (*scene)->findComponent<Transform>(*source_handle)->position = {3.0F, 0.0F, -1.0F};
    STAR_CHECK((*scene)->queueAddComponent(*source_handle, componentTypeId<AudioSource>(), &source));
    STAR_CHECK((*scene)->queueAddComponent(*listener_handle, componentTypeId<AudioListener>()));
    STAR_CHECK(world.beginPlay());
    STAR_CHECK(world.tick(0.0F));

    std::array<float, 4096> samples{};
    const auto balance = [&samples] {
        float result = 0.0F;
        for (std::size_t index = 0; index < samples.size(); index += 2) {
            result += std::abs(samples[index + 1]) - std::abs(samples[index]);
        }
        return result;
    };
    STAR_CHECK(world.mixAudio(samples) && balance() > 1.0F);
    (*scene)->findComponent<Transform>(*source_handle)->position.x = -3.0F;
    STAR_CHECK(world.tick(0.0F));
    STAR_CHECK(world.mixAudio(samples) && balance() < -1.0F);
    STAR_CHECK(world.unloadScene(**scene));
    STAR_CHECK(world.mixAudio(samples));
    STAR_CHECK(std::ranges::all_of(samples, [](float value) { return std::abs(value) < 0.00001F; }));
    STAR_CHECK(world.endPlay());
}

#ifdef STAR_TEST_SCENE_PHYSICS
STAR_TEST(sceneSteps2DBodiesAndReleasesPhysicsAtEndPlay) {
    using namespace star;
    World world;
    auto scene = world.createScene();
    STAR_CHECK(scene);
    const auto floor = (*scene)->createObject("Floor");
    const auto ball = (*scene)->createObject("Ball");
    STAR_CHECK(floor && ball);
    (*scene)->findComponent<Transform>(*floor)->position.y = -0.5F;
    (*scene)->findComponent<Transform>(*ball)->position = {0.0F, 3.0F, 7.0F};
    const BoxCollider2D box{{5.0F, 0.5F}, {}, 0.0F};
    const RigidBody2D dynamic_body{.motion = RigidBodyMotion::Dynamic, .fixed_rotation = true};
    STAR_CHECK((*scene)->queueAddComponent(*floor, componentTypeId<RigidBody2D>()));
    STAR_CHECK((*scene)->queueAddComponent(*floor, componentTypeId<BoxCollider2D>(), &box));
    STAR_CHECK((*scene)->queueAddComponent(*ball, componentTypeId<RigidBody2D>(), &dynamic_body));
    STAR_CHECK((*scene)->queueAddComponent(*ball, componentTypeId<CircleCollider2D>()));
    STAR_CHECK(world.configureFixedStep(1.0F / 120.0F, 4));
    STAR_CHECK(world.beginPlay());
    for (int step = 0; step < 120; ++step) {
        STAR_CHECK(world.tick(1.0F / 120.0F));
    }
    const auto position = (*scene)->findComponent<Transform>(*ball)->position;
    STAR_CHECK(std::abs(position.y - 0.5F) < 0.05F && position.z == 7.0F);
    STAR_CHECK((*scene)->applyPhysicsImpulse2D(*ball, {0.0F, 5.0F}));
    STAR_CHECK(world.tick(1.0F / 30.0F));
    STAR_CHECK((*scene)->findComponent<Transform>(*ball)->position.y > position.y);
    STAR_CHECK((*scene)->queueRemoveComponent(*ball, componentTypeId<CircleCollider2D>()));
    STAR_CHECK(world.tick(1.0F / 60.0F));
    STAR_CHECK(!(*scene)->setPhysicsVelocity2D(*ball, {}));
    STAR_CHECK(world.endPlay());
    STAR_CHECK(!(*scene)->applyPhysicsImpulse2D(*floor, {}));
    STAR_CHECK(world.unloadScene(**scene));
}

STAR_TEST(sceneBuildsTilemapChainCollidersFromSolidTiles) {
    using namespace star;
    struct LevelFiles {
        Guid map = Guid::generate();
        std::filesystem::path directory = std::filesystem::temp_directory_path() / Guid::generate().toString();
        ~LevelFiles() {
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        }
    } files;
    STAR_CHECK(std::filesystem::create_directory(files.directory));
    const TilesetAsset tileset{Guid::generate(), 16, 16, {{"Stone", {0, 0, 16, 16}, 0xffffffffU, true}}};
    const auto tileset_document = writeTileset(tileset);
    STAR_CHECK(tileset_document);
    // Row zero is the top row: a two tile platform two rows above a full ground row.
    const TilemapAsset map{"Terrain.tileset", 6, 4, {{"Terrain", {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0,
                                                                  0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1}}}};
    const auto map_document = writeTilemap(map);
    STAR_CHECK(map_document);
    const auto write_archive = [](const std::filesystem::path &path, const serialization::ArchiveDocument &document) {
        const auto yaml = serialization::writeYaml(document);
        if (!yaml) {
            return false;
        }
        std::ofstream output(path, std::ios::binary);
        output << *yaml;
        return output.good();
    };

    AssetManager tile_assets;
    World world;
    const auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    world.setAssetManager(&tile_assets);
    STAR_CHECK(scene.setTilemapDirectory(files.directory));
    const auto level = scene.createObject("Level");
    const auto standing = scene.createObject("Standing");
    const auto falling = scene.createObject("Falling");
    STAR_CHECK(level && standing && falling);
    const TilemapCollider2D collider{files.map};
    STAR_CHECK(scene.queueAddComponent(*level, componentTypeId<RigidBody2D>()));
    STAR_CHECK(scene.queueAddComponent(*level, componentTypeId<TilemapCollider2D>(), &collider));
    const RigidBody2D dynamic{.motion = RigidBodyMotion::Dynamic, .fixed_rotation = true};
    for (const auto object : {*standing, *falling}) {
        STAR_CHECK(scene.queueAddComponent(object, componentTypeId<RigidBody2D>(), &dynamic));
        STAR_CHECK(scene.queueAddComponent(object, componentTypeId<CircleCollider2D>()));
    }
    scene.findComponent<Transform>(*standing)->position = {3.0F, 6.0F, 0.0F};
    scene.findComponent<Transform>(*falling)->position = {1.0F, 6.0F, 0.0F};
    constexpr float step = 1.0F / 120.0F;
    STAR_CHECK(world.configureFixedStep(step, 4));
    STAR_CHECK(world.beginPlay());
    // Without the map on disk the chain cannot be built, and the failure surfaces as a component error.
    const auto missing = world.tick(step);
    STAR_CHECK(!missing && missing.error() == SceneError::InvalidComponent);
    STAR_CHECK(write_archive(files.directory / "Terrain.tileset", *tileset_document));
    STAR_CHECK(write_archive(files.directory / (files.map.toString() + ".tilemap"), *map_document));
    mountTilemap(tile_assets, files.directory, files.map, map, tileset);
    for (int frame = 0; frame < 180; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    const auto y = [&](ObjectHandle object) { return scene.findComponent<Transform>(object)->position.y; };
    // The platform's merged top run holds one ball up while the other falls through the gap to the ground.
    STAR_CHECK(std::abs(y(*standing) - 3.5F) < 0.05F);
    STAR_CHECK(std::abs(y(*falling) - 1.5F) < 0.05F);
    STAR_CHECK(scene.applyPhysicsImpulse2D(*standing, {0.0F, 4.0F}));
    STAR_CHECK(world.tick(step) && y(*standing) > 3.5F);
    for (int frame = 0; frame < 180; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    STAR_CHECK(std::abs(y(*standing) - 3.5F) < 0.05F);
    STAR_CHECK(scene.queueRemoveComponent(*level, componentTypeId<TilemapCollider2D>()));
    STAR_CHECK(world.tick(step));
    STAR_CHECK(world.endPlay());
}

STAR_TEST(sceneOneWayTilemapCollidersOnlyBlockFromAbove) {
    using namespace star;
    struct LevelFiles {
        Guid map = Guid::generate();
        std::filesystem::path directory = std::filesystem::temp_directory_path() / Guid::generate().toString();
        ~LevelFiles() {
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        }
    } files;
    STAR_CHECK(std::filesystem::create_directory(files.directory));
    const TilesetAsset tileset{Guid::generate(), 16, 16, {{"Plank", {0, 0, 16, 16}, 0xffffffffU, true}}};
    const auto tileset_document = writeTileset(tileset);
    STAR_CHECK(tileset_document);
    // A three tile plank with nothing around it, so both directions can be observed in open air.
    const TilemapAsset map{"Terrain.tileset", 8, 4, {{"Terrain", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0,
                                                                  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}};
    const auto map_document = writeTilemap(map);
    STAR_CHECK(map_document);
    const auto write_archive = [](const std::filesystem::path &path, const serialization::ArchiveDocument &document) {
        const auto yaml = serialization::writeYaml(document);
        if (!yaml) {
            return false;
        }
        std::ofstream output(path, std::ios::binary);
        output << *yaml;
        return output.good();
    };
    STAR_CHECK(write_archive(files.directory / "Terrain.tileset", *tileset_document));
    STAR_CHECK(write_archive(files.directory / (files.map.toString() + ".tilemap"), *map_document));

    AssetManager tile_assets;
    World world;
    const auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    world.setAssetManager(&tile_assets);
    STAR_CHECK(scene.setTilemapDirectory(files.directory));
    mountTilemap(tile_assets, files.directory, files.map, map, tileset);
    const auto level = scene.createObject("Plank");
    const auto blocked = scene.createObject("Blocked");
    const auto passing = scene.createObject("Passing");
    STAR_CHECK(level && blocked && passing);
    const TilemapCollider2D collider{files.map, 1.0F, true};
    STAR_CHECK(scene.queueAddComponent(*level, componentTypeId<RigidBody2D>()));
    STAR_CHECK(scene.queueAddComponent(*level, componentTypeId<TilemapCollider2D>(), &collider));
    const RigidBody2D dynamic{.motion = RigidBodyMotion::Dynamic, .fixed_rotation = true};
    for (const auto object : {*blocked, *passing}) {
        STAR_CHECK(scene.queueAddComponent(object, componentTypeId<RigidBody2D>(), &dynamic));
        STAR_CHECK(scene.queueAddComponent(object, componentTypeId<CircleCollider2D>()));
    }
    scene.findComponent<Transform>(*blocked)->position = {2.5F, 5.0F, 0.0F};
    scene.findComponent<Transform>(*passing)->position = {4.5F, 1.0F, 0.0F};
    constexpr float step = 1.0F / 120.0F;
    STAR_CHECK(world.configureFixedStep(step, 4));
    STAR_CHECK(world.beginPlay());
    STAR_CHECK(world.tick(step));
    STAR_CHECK(scene.setPhysicsVelocity2D(*passing, {0.0F, 12.0F}));
    for (int frame = 0; frame < 600; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    const auto y = [&](ObjectHandle object) { return scene.findComponent<Transform>(object)->position.y; };
    // The ball dropped from above rests on the plank, the one launched from below crosses it and lands on top.
    STAR_CHECK(std::abs(y(*blocked) - 3.5F) < 0.05F);
    STAR_CHECK(std::abs(y(*passing) - 3.5F) < 0.05F);
    STAR_CHECK(world.endPlay());
}

STAR_TEST(sceneLoadsBakedConvexPartsAndSynchronizes3DBodies) {
    using namespace star;
    struct ColliderFiles {
        Guid model = Guid::generate();
        std::filesystem::path directory = std::filesystem::temp_directory_path() / Guid::generate().toString();
        std::filesystem::path path = directory / (model.toString() + ".smdl");
        ~ColliderFiles() {
            std::error_code error;
            std::filesystem::remove(path, error);
            std::filesystem::remove(directory, error);
        }
    } files;
    STAR_CHECK(std::filesystem::create_directory(files.directory));
    World world;
    const auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    STAR_CHECK(scene.setConvexColliderDirectory(files.directory));
    const auto floor = scene.createObject("Compound floor");
    const auto supported = scene.createObject("Supported ball");
    const auto gap = scene.createObject("Ball in gap");
    STAR_CHECK(floor && supported && gap);
    const MeshRenderer mesh{.mesh = files.model, .materials = {}};
    STAR_CHECK(scene.queueAddComponent(*floor, componentTypeId<MeshRenderer>(), &mesh));
    STAR_CHECK(scene.queueAddComponent(*floor, componentTypeId<RigidBody3D>()));
    STAR_CHECK(scene.queueAddComponent(*floor, componentTypeId<ConvexCollider3D>()));
    const RigidBody3D dynamic{.motion = RigidBodyMotion::Dynamic, .linear_damping = 0.0F};
    for (const auto object : {*supported, *gap}) {
        STAR_CHECK(scene.queueAddComponent(object, componentTypeId<RigidBody3D>(), &dynamic));
        STAR_CHECK(scene.queueAddComponent(object, componentTypeId<SphereCollider3D>()));
    }
    scene.findComponent<Transform>(*supported)->position = {-2.0F, 2.0F, 0.0F};
    scene.findComponent<Transform>(*gap)->position = {0.0F, 2.0F, 0.0F};
    constexpr float step = 1.0F / 120.0F;
    STAR_CHECK(world.configureFixedStep(step, 4));
    STAR_CHECK(world.beginPlay());
    const auto missing = world.tick(step);
    STAR_CHECK(!missing && missing.error() == SceneError::InvalidComponent);

    StaticModelAsset model;
    for (const float center : {-2.0F, 2.0F}) {
        auto &part = model.parts.emplace_back();
        for (const float x : {center - 0.75F, center + 0.75F}) {
            for (const float y : {-0.5F, 0.0F}) {
                for (const float z : {-0.75F, 0.75F}) {
                    part.vertices.push_back({{x, y, z}, {}, {}});
                }
            }
        }
        part.indices = {0, 1, 2, 1, 3, 2, 4, 6, 5, 5, 6, 7, 0, 4, 1, 1, 4, 5,
                        2, 3, 6, 3, 7, 6, 0, 2, 4, 2, 6, 4, 1, 5, 3, 3, 5, 7};
    }
    const auto payload = writeModelAsset(model);
    STAR_CHECK(payload);
    std::ofstream file(files.path, std::ios::binary);
    file.write(reinterpret_cast<const char *>(payload->data()), static_cast<std::streamsize>(payload->size()));
    file.close();
    STAR_CHECK(file);
    for (int frame = 0; frame < 120; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    const auto y = [&](ObjectHandle object) { return scene.findComponent<Transform>(object)->position.y; };
    STAR_CHECK(std::abs(y(*supported) - 0.5F) < 0.05F);
    STAR_CHECK(y(*gap) < -2.0F);
    STAR_CHECK(scene.applyPhysicsImpulse3D(*supported, {0.0F, 2.0F, 0.0F}));
    STAR_CHECK(world.tick(step) && y(*supported) > 0.5F);
    scene.findComponent<Transform>(*floor)->position.x = 20.0F;
    for (int frame = 0; frame < 100; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    STAR_CHECK(y(*supported) < -0.5F);
    STAR_CHECK(scene.queueRemoveComponent(*supported, componentTypeId<SphereCollider3D>()));
    STAR_CHECK(scene.commitCommands() && world.tick(step));
    STAR_CHECK(!scene.setPhysicsVelocity3D(*supported, {}));
    STAR_CHECK(world.endPlay());
    STAR_CHECK(!scene.setPhysicsVelocity3D(*gap, {}));
}
STAR_TEST(sceneMoves2DCharacterFromComponents) {
    using namespace star;
    World world;
    auto scene = world.createScene();
    STAR_CHECK(scene);
    const auto floor = (*scene)->createObject("Floor");
    const auto player = (*scene)->createObject("Player");
    STAR_CHECK(floor && player);
    (*scene)->findComponent<Transform>(*floor)->position.y = -0.5F;
    (*scene)->findComponent<Transform>(*player)->position = {0.0F, 0.1F, 0.0F};
    const BoxCollider2D box{{6.0F, 0.5F}, {}, 0.0F};
    STAR_CHECK((*scene)->queueAddComponent(*floor, componentTypeId<RigidBody2D>()));
    STAR_CHECK((*scene)->queueAddComponent(*floor, componentTypeId<BoxCollider2D>(), &box));
    STAR_CHECK((*scene)->queueAddComponent(*player, componentTypeId<CharacterController2D>()));
    constexpr float step = 1.0F / 120.0F;
    STAR_CHECK(world.configureFixedStep(step, 4));
    STAR_CHECK(world.beginPlay());
    for (int frame = 0; frame < 60; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    const auto standing = (*scene)->findComponent<Transform>(*player)->position;
    STAR_CHECK(std::abs(standing.y) < 0.05F);
    STAR_CHECK((*scene)->movePhysicsCharacter2D(*player, {2.0F, 0.0F}));
    for (int frame = 0; frame < 60; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    STAR_CHECK((*scene)->findComponent<Transform>(*player)->position.x > 0.5F);
    STAR_CHECK(world.endPlay());
    STAR_CHECK(!(*scene)->movePhysicsCharacter2D(*player, {}));
    STAR_CHECK(world.unloadScene(**scene));
}

STAR_TEST(sceneMoves3DCharacterAndConstrainsJointComponents) {
    using namespace star;
    World world;
    auto scene = world.createScene();
    STAR_CHECK(scene);
    const auto floor = (*scene)->createObject("Floor");
    const auto player = (*scene)->createObject("Player");
    const auto anchor = (*scene)->createObject("Anchor");
    const auto hanging = (*scene)->createObject("Hanging");
    STAR_CHECK(floor && player && anchor && hanging);
    (*scene)->findComponent<Transform>(*floor)->position.y = -0.5F;
    (*scene)->findComponent<Transform>(*player)->position = {0.0F, 0.1F, 0.0F};
    (*scene)->findComponent<Transform>(*anchor)->position = {6.0F, 4.0F, 0.0F};
    (*scene)->findComponent<Transform>(*hanging)->position = {6.0F, 3.0F, 0.0F};
    const BoxCollider3D floor_box{{8.0F, 0.5F, 8.0F}};
    const BoxCollider3D block{{0.4F, 0.4F, 0.4F}};
    const RigidBody3D dynamic{.motion = RigidBodyMotion::Dynamic, .linear_damping = 0.0F};
    STAR_CHECK((*scene)->queueAddComponent(*floor, componentTypeId<RigidBody3D>()));
    STAR_CHECK((*scene)->queueAddComponent(*floor, componentTypeId<BoxCollider3D>(), &floor_box));
    STAR_CHECK((*scene)->queueAddComponent(*player, componentTypeId<CharacterController3D>()));
    STAR_CHECK((*scene)->queueAddComponent(*anchor, componentTypeId<RigidBody3D>()));
    STAR_CHECK((*scene)->queueAddComponent(*anchor, componentTypeId<BoxCollider3D>(), &block));
    STAR_CHECK((*scene)->queueAddComponent(*hanging, componentTypeId<RigidBody3D>(), &dynamic));
    STAR_CHECK((*scene)->queueAddComponent(*hanging, componentTypeId<BoxCollider3D>(), &block));
    const FixedJoint3D joint{.connected_body = (*scene)->findObject(*anchor)->getGuid()};
    STAR_CHECK((*scene)->queueAddComponent(*hanging, componentTypeId<FixedJoint3D>(), &joint));
    constexpr float step = 1.0F / 120.0F;
    STAR_CHECK(world.configureFixedStep(step, 4));
    STAR_CHECK(world.beginPlay());
    for (int frame = 0; frame < 60; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    STAR_CHECK(std::abs((*scene)->findComponent<Transform>(*player)->position.y) < 0.05F);
    const auto hung = (*scene)->findComponent<Transform>(*hanging)->position;
    STAR_CHECK(hung.y > 2.5F && std::abs(hung.x - 6.0F) < 0.1F);
    STAR_CHECK((*scene)->movePhysicsCharacter3D(*player, {2.0F, 0.0F}));
    for (int frame = 0; frame < 60; ++frame) {
        STAR_CHECK(world.tick(step));
    }
    STAR_CHECK((*scene)->findComponent<Transform>(*player)->position.x > 0.5F);
    STAR_CHECK(world.endPlay());
    STAR_CHECK(!(*scene)->movePhysicsCharacter3D(*player, {}));
    STAR_CHECK(world.unloadScene(**scene));
}
#endif

STAR_TEST(sceneCreatesObjectsAndResolvesTheirIdentity) {
    star::World world;
    auto created = world.createScene();
    STAR_CHECK(created.has_value());
    star::Scene &scene = **created;
    const auto handle = scene.createObject("Player");
    STAR_CHECK(handle.has_value());
    const auto *object = scene.findObject(*handle);
    STAR_CHECK(object != nullptr);
    STAR_CHECK(object->getGuid().isValid());
    STAR_CHECK(object->getHandle() == *handle);
    STAR_CHECK(object->getName() == "Player");
    STAR_CHECK(&object->getScene() == &scene);
    STAR_CHECK(&object->getWorld() == &world);
    STAR_CHECK(scene.findObject(object->getGuid()) == object);
    STAR_CHECK(scene.getObjectCount() == 1);
    const auto duplicate = scene.createObject("Duplicate", object->getGuid());
    STAR_CHECK(!duplicate && duplicate.error() == star::SceneError::DuplicateGuid);
    const auto invalid = scene.createObject("Invalid", {});
    STAR_CHECK(!invalid && invalid.error() == star::SceneError::InvalidGuid);
    STAR_CHECK(scene.getObjectCount() == 1);
}

STAR_TEST(sceneInvalidatesDeletedHandlesOnlyAtCommit) {
    star::World world;
    auto created = world.createScene();
    STAR_CHECK(created.has_value());
    star::Scene &scene = **created;
    const auto first = scene.createObject("First");
    const auto second = scene.createObject("Second");
    STAR_CHECK(first && second);
    const auto guid = scene.findObject(*first)->getGuid();
    STAR_CHECK(scene.queueDestroy(*first).has_value());
    STAR_CHECK(scene.queueDestroy(*first).has_value());
    STAR_CHECK(scene.findObject(*first)->isPendingDestroy());
    STAR_CHECK(scene.findObject(guid) == scene.findObject(*first));
    STAR_CHECK(scene.getObjectCount() == 2);

    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.findObject(*first) == nullptr);
    STAR_CHECK(scene.findObject(guid) == nullptr);
    STAR_CHECK(scene.findObject(*second) != nullptr);
    STAR_CHECK(scene.getObjectCount() == 1);
    const auto stale = scene.queueDestroy(*first);
    STAR_CHECK(!stale && stale.error() == star::SceneError::InvalidHandle);
    const auto restored = scene.createObject("Restored", guid);
    STAR_CHECK(restored && *restored != *first);
    STAR_CHECK(scene.findObject(*first) == nullptr);
    STAR_CHECK(scene.findObject(guid) == scene.findObject(*restored));
}

STAR_TEST(sceneRejectsHandlesFromOtherAndUnloadedScenes) {
    star::World world;
    star::World other_world;
    auto first_scene = world.createScene();
    auto second_scene = other_world.createScene();
    STAR_CHECK(first_scene && second_scene);
    const auto first = (*first_scene)->createObject("First");
    const auto second = (*second_scene)->createObject("Second");
    STAR_CHECK(first && second);
    STAR_CHECK(!world.unloadScene(**second_scene));
    STAR_CHECK((*second_scene)->findObject(*first) == nullptr);
    STAR_CHECK((*first_scene)->findObject(*second) == nullptr);
    STAR_CHECK((*first_scene)->findObject(star::ObjectHandle{}) == nullptr);
    STAR_CHECK(world.unloadScene(**first_scene));
    auto replacement = world.createScene();
    STAR_CHECK(replacement.has_value());
    STAR_CHECK((*replacement)->createObject("Replacement").has_value());
    STAR_CHECK((*replacement)->findObject(*first) == nullptr);
}

} // namespace

namespace scene_test {

struct alignas(64) Velocity {
    int value = 1;
};

struct Position {
    int value = 2;
};

struct Counted {
    static inline int count = 0;
    Counted() noexcept { ++count; }
    Counted(const Counted &) noexcept { ++count; }
    ~Counted() { --count; }
};

} // namespace scene_test

template <> struct star::ComponentTraits<scene_test::Velocity> {
    static constexpr auto name = "scene_test::Velocity";
};
template <> struct star::ComponentTraits<scene_test::Position> {
    static constexpr auto name = "scene_test::Position";
};
template <> struct star::ComponentTraits<scene_test::Counted> {
    static constexpr auto name = "scene_test::Counted";
};

namespace {

template <class T> star::reflect::TypeInfo componentInfo(star::reflect::ModuleId owner) {
    return {star::componentTypeId<T>(),
            star::ComponentTraits<T>::name,
            star::reflect::TypeKind::Struct,
            sizeof(T),
            alignof(T),
            {},
            star::reflect::makeTypeOps<T>(),
            owner,
            1,
            nullptr};
}

STAR_TEST(sceneQueriesRegisteredComponentsAndDefersStructuralChanges) {
    using namespace scene_test;
    const auto velocity = componentInfo<Velocity>(1);
    const auto position = componentInfo<Position>(1);
    star::World world;
    auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    STAR_CHECK(scene.registerComponent(velocity));
    STAR_CHECK(scene.registerComponent(position));
    const auto duplicate = scene.registerComponent(velocity);
    STAR_CHECK(!duplicate && duplicate.error() == star::SceneError::DuplicateComponent);
    auto malformed = velocity;
    malformed.alignment = 3;
    const auto invalid = scene.registerComponent(malformed);
    STAR_CHECK(!invalid && invalid.error() == star::SceneError::InvalidComponent);

    const auto first = scene.createObject("First");
    const auto second = scene.createObject("Second");
    STAR_CHECK(first && second);
    const Velocity initial{7};
    STAR_CHECK(scene.queueAddComponent(*first, velocity.id, &initial));
    STAR_CHECK(scene.queueAddComponent(*first, position.id));
    STAR_CHECK(scene.queueAddComponent(*second, velocity.id));
    STAR_CHECK(scene.findComponent<Position>(*first) == nullptr);
    STAR_CHECK(scene.commitCommands());
    const auto *value = scene.findComponent<Velocity>(*first);
    STAR_CHECK(value != nullptr && value->value == 7);
    STAR_CHECK(reinterpret_cast<std::uintptr_t>(value) % alignof(Velocity) == 0);

    int visits = 0;
    bool was_deferred = false;
    bool was_protected = false;
    const auto queried = scene.each<const Velocity, Position>(
        [&](star::ObjectHandle handle, const Velocity &speed, Position &location) noexcept {
            ++visits;
            location.value += speed.value;
            const auto removed = scene.queueRemoveComponent(handle, velocity.id);
            const auto committed = scene.commitCommands();
            was_deferred = removed.has_value() && !committed && committed.error() == star::SceneError::Busy &&
                           scene.findComponent<Velocity>(handle) == &speed;
            const auto blocked = scene.createObject("Invalid");
            was_protected = !blocked && blocked.error() == star::SceneError::Busy && !world.unloadScene(scene);
        });
    STAR_CHECK(queried && visits == 1);
    STAR_CHECK(was_deferred && was_protected);
    STAR_CHECK(scene.findComponent<Position>(*first)->value == 9);
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.findComponent<Velocity>(*first) == nullptr);
    STAR_CHECK(scene.findComponent<Velocity>(*second) != nullptr);
}

STAR_TEST(sceneUnregisterDestroysLiveAndQueuedComponentValues) {
    using scene_test::Counted;
    const auto component = componentInfo<Counted>(23);
    star::World world;
    auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    STAR_CHECK(scene.registerComponent(component));
    const auto object = scene.createObject("Object");
    STAR_CHECK(object);
    STAR_CHECK(scene.queueAddComponent(*object, component.id));
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.queueAddComponent(*object, component.id));
    STAR_CHECK(Counted::count == 2);
    STAR_CHECK(scene.unregisterComponents(component.owner));
    STAR_CHECK(Counted::count == 0);
    STAR_CHECK(scene.findComponent<Counted>(*object) == nullptr);
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.registerComponent(component));
    STAR_CHECK(scene.queueAddComponent(*object, component.id));
    STAR_CHECK(scene.queueDestroy(*object));
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(Counted::count == 0);
}

} // namespace

namespace {

STAR_TEST(scenePropagatesTransformsAndRejectsPendingCycles) {
    star::World world;
    auto created = world.createScene();
    auto other = world.createScene();
    STAR_CHECK(created && other);
    auto &scene = **created;
    const auto root = scene.createObject("Root");
    const auto child = scene.createObject("Child");
    const auto leaf = scene.createObject("Leaf");
    const auto sibling = scene.createObject("Sibling");
    const auto foreign = (*other)->createObject("Foreign");
    STAR_CHECK(root && child && leaf && sibling && foreign);

    scene.findComponent<star::Transform>(*root)->position = {10.0F, 0.0F, 0.0F};
    scene.findComponent<star::Transform>(*child)->position = {2.0F, 0.0F, 0.0F};
    STAR_CHECK(scene.queueSetParent(*child, *root, false));
    STAR_CHECK(scene.queueSetParent(*leaf, *child, false));
    STAR_CHECK(scene.queueSetParent(*sibling, *root, false));
    STAR_CHECK(scene.findHierarchy(*child)->parent == star::ObjectHandle{});
    const auto cyclic = scene.queueSetParent(*root, *leaf, false);
    STAR_CHECK(!cyclic && cyclic.error() == star::SceneError::HierarchyCycle);
    const auto cross_scene = scene.queueSetParent(*root, *foreign, false);
    STAR_CHECK(!cross_scene && cross_scene.error() == star::SceneError::InvalidHandle);
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.findHierarchy(*root)->child_count == 2);
    STAR_CHECK(scene.findHierarchy(*child)->next_sibling == *sibling);
    STAR_CHECK(scene.findHierarchy(*sibling)->sibling_index == 1);
    STAR_CHECK(scene.findHierarchy(*leaf)->depth == 2);
    STAR_CHECK(scene.findWorldTransform(*leaf)->matrix.transformPoint({}).x == 12.0F);

    const auto changed = scene.each<star::Transform>([&](star::ObjectHandle handle, star::Transform &local) noexcept {
        if (handle == *root) {
            local.position.x = 20.0F;
        }
    });
    STAR_CHECK(changed);
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.findWorldTransform(*leaf)->matrix.transformPoint({}).x == 22.0F);
    STAR_CHECK(scene.queueDestroy(*child));
    STAR_CHECK(scene.findObject(*leaf)->isPendingDestroy());
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.findObject(*child) == nullptr && scene.findObject(*leaf) == nullptr);
    STAR_CHECK(scene.findHierarchy(*root)->first_child == *sibling);
    STAR_CHECK(scene.findHierarchy(*sibling)->sibling_index == 0);
}

STAR_TEST(sceneReparentsAcrossRotatedScaledTransformsAndReportsSingularParents) {
    star::World world;
    auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    const auto parent = scene.createObject("Parent");
    const auto child = scene.createObject("Child");
    STAR_CHECK(parent && child);
    auto *parent_object = scene.findObject(*parent);
    auto *child_object = scene.findObject(*child);
    parent_object->setTransform({{3.0F, 4.0F, 0.0F}, star::math::Quat::fromAxisAngle({0, 0, 1}, 0.7F), {2, 2, 2}});
    child_object->setTransform({{8.0F, 3.0F, 1.0F}, star::math::Quat::fromAxisAngle({1, 0, 0}, 1.0F), {-1, 2, 3}});
    STAR_CHECK(scene.commitCommands());
    const auto point = star::math::Vec3{0.5F, 0.5F, 0.5F};
    const auto before = child_object->getWorldTransform().matrix.transformPoint(point);
    STAR_CHECK(child_object->setParent(parent_object));
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(child_object->getParent() == parent_object);
    STAR_CHECK(star::math::length(child_object->getWorldTransform().matrix.transformPoint(point) - before) < 1e-4F);
    STAR_CHECK(child_object->setParent(nullptr));
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(child_object->getParent() == nullptr);
    STAR_CHECK(star::math::length(child_object->getWorldTransform().matrix.transformPoint(point) - before) < 1e-4F);

    scene.findComponent<star::Transform>(*parent)->scale.x = 0.0F;
    STAR_CHECK(child_object->setParent(parent_object));
    const auto incompatible = scene.commitCommands();
    STAR_CHECK(!incompatible && incompatible.error() == star::SceneError::IncompatibleTransform);
    STAR_CHECK(child_object->getParent() == nullptr);
}

STAR_TEST(sceneRegistersOptionalBuiltinsAndKeepsRequiredLocalTransform) {
    star::World world;
    auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    const auto object = scene.createObject("Object");
    STAR_CHECK(object && scene.findComponent<star::Transform>(*object) != nullptr);
    const auto removed = scene.queueRemoveComponent(*object, star::componentTypeId<star::Transform>());
    STAR_CHECK(!removed && removed.error() == star::SceneError::RequiredComponent);
    STAR_CHECK(scene.queueAddComponent(*object, star::componentTypeId<star::Camera>()));
    STAR_CHECK(scene.queueAddComponent(*object, star::componentTypeId<star::Light>()));
    STAR_CHECK(scene.queueAddComponent(*object, star::componentTypeId<star::MeshRenderer>()));
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.findComponent<star::Camera>(*object)->near_plane > 0.0F);
    STAR_CHECK(scene.findComponent<star::Light>(*object)->intensity == 1.0F);
    STAR_CHECK(scene.findComponent<star::MeshRenderer>(*object)->cast_shadows);
}

} // namespace

namespace {

enum class LifecycleEvent { Created, Enabled, Begun, Stopped, DestroyedPlay, UnloadedPlay, Disabled, Destroyed };

struct LifecycleLog {
    std::array<LifecycleEvent, 24> events{};
    std::size_t count = 0;
    bool had_transform = false;
    bool queued_only = false;
    star::SpawnToken nested;

    void record(LifecycleEvent event) noexcept { events[count++] = event; }

    bool matches(std::initializer_list<LifecycleEvent> expected) const noexcept {
        return std::ranges::equal(std::span(events.data(), count), expected);
    }
};

class LifecycleObject final : public star::GameObject {
  public:
    explicit LifecycleObject(LifecycleLog &log, bool spawn_on_create = false) noexcept
        : m_log(log), m_spawn_on_create(spawn_on_create) {}

  private:
    void onCreate() noexcept override {
        m_log.record(LifecycleEvent::Created);
        m_log.had_transform = tryGetComponent<const star::Transform>() != nullptr;
        if (m_spawn_on_create) {
            const auto nested = getScene().queueSpawn("Nested");
            if (nested) {
                m_log.nested = *nested;
                const auto commit = getScene().commitCommands();
                m_log.queued_only = !commit && commit.error() == star::SceneError::Busy;
            }
        }
    }

    void onEnable() noexcept override { m_log.record(LifecycleEvent::Enabled); }
    void onBeginPlay() noexcept override { m_log.record(LifecycleEvent::Begun); }

    void onEndPlay(star::EndPlayReason reason) noexcept override {
        using enum star::EndPlayReason;
        switch (reason) {
        case WorldStopped:
            m_log.record(LifecycleEvent::Stopped);
            break;
        case Destroyed:
            m_log.record(LifecycleEvent::DestroyedPlay);
            break;
        case SceneUnloaded:
            m_log.record(LifecycleEvent::UnloadedPlay);
            break;
        }
    }

    void onDisable() noexcept override { m_log.record(LifecycleEvent::Disabled); }
    void onDestroy() noexcept override { m_log.record(LifecycleEvent::Destroyed); }

    LifecycleLog &m_log;
    bool m_spawn_on_create;
};

STAR_TEST(sceneSpawnsDerivedObjectsAndDefersLifecycleCommandsToNextCommit) {
    using enum LifecycleEvent;
    LifecycleLog log;
    star::World world;
    const auto created = world.createScene();
    STAR_CHECK(created && world.beginPlay());
    auto &scene = **created;
    const auto token = scene.queueSpawn("Derived", std::make_unique<LifecycleObject>(log, true));
    STAR_CHECK(token && scene.resolve(*token) == star::ObjectHandle{});
    STAR_CHECK(scene.commitCommands());
    const auto handle = scene.resolve(*token);
    STAR_CHECK(scene.findObject(handle) != nullptr);
    STAR_CHECK(log.matches({Created, Enabled, Begun}));
    STAR_CHECK(log.had_transform && log.queued_only);
    STAR_CHECK(scene.resolve(log.nested) == star::ObjectHandle{});
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(scene.resolve(log.nested) != star::ObjectHandle{});

    const auto guid = scene.findObject(handle)->getGuid();
    STAR_CHECK(scene.findObject(handle)->destroy());
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(log.matches({Created, Enabled, Begun, DestroyedPlay, Disabled, Destroyed}));
    STAR_CHECK(scene.resolve(*token) == star::ObjectHandle{});
    STAR_CHECK(scene.createObject("Restored", guid));
    STAR_CHECK(scene.resolve(*token) == star::ObjectHandle{});
}

STAR_TEST(worldTransitionsPlayAndPropagatesHierarchyActivity) {
    using enum LifecycleEvent;
    LifecycleLog log;
    star::World world;
    const auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    const auto parent = scene.createObject("Parent");
    const auto token = scene.queueSpawn("Child", std::make_unique<LifecycleObject>(log));
    STAR_CHECK(parent && token && scene.commitCommands());
    const auto child = scene.resolve(*token);
    STAR_CHECK(scene.queueSetParent(child, *parent));
    scene.findObject(*parent)->setActive(false);
    STAR_CHECK(world.beginPlay());
    STAR_CHECK(!scene.findObject(child)->isActiveInHierarchy());
    STAR_CHECK(log.matches({Created, Enabled, Disabled}));
    scene.findObject(*parent)->setActive(true);
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(log.matches({Created, Enabled, Disabled, Enabled, Begun}));
    STAR_CHECK(world.endPlay() && world.endPlay());
    STAR_CHECK(world.beginPlay());
    STAR_CHECK(world.unloadScene(scene));
    STAR_CHECK(
        log.matches({Created, Enabled, Disabled, Enabled, Begun, Stopped, Begun, UnloadedPlay, Disabled, Destroyed}));
}

} // namespace

namespace {

class TestSystem final : public star::System {
  public:
    explicit TestSystem(std::move_only_function<void(star::SystemContext &) noexcept> run) : m_run(std::move(run)) {}

    void execute(star::SystemContext &context) noexcept override { m_run(context); }

  private:
    std::move_only_function<void(star::SystemContext &) noexcept> m_run;
};

STAR_TEST(worldSchedulesSystemsAndCommitsBetweenPhases) {
    using namespace star;
    auto position = componentInfo<scene_test::Position>(1);
    World world;
    const auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    STAR_CHECK(scene.registerComponent(position));
    const auto handle = scene.createObject("Object");
    STAR_CHECK(handle);
    const auto transform = componentTypeId<Transform>();
    constexpr reflect::TypeId writer_id = 1;
    constexpr reflect::TypeId reader_id = 2;
    constexpr reflect::TypeId physics_id = 3;
    bool writer_ok = false;
    bool reader_ok = false;
    int steps = 0;
    SystemDescriptor reader;
    reader.id = reader_id;
    reader.phase = TickPhase::PrePhysics;
    reader.reads = {transform, position.id};
    reader.after = {writer_id};
    reader.parallel = true;
    STAR_CHECK(world.registerSystem(
        std::move(reader), std::make_unique<TestSystem>([&](SystemContext &ctx) noexcept {
            float written = 0;
            int components = 0;
            const auto queried = ctx.each<const Transform>(
                [&](ObjectHandle, const Transform &value) noexcept { written = value.position.x; });
            const auto deferred =
                ctx.each<const scene_test::Position>([&](ObjectHandle, const auto &) noexcept { ++components; });
            const auto denied = ctx.each<Transform>([](ObjectHandle, Transform &) noexcept {});
            reader_ok = queried && deferred && !denied && denied.error() == SceneError::UndeclaredAccess &&
                        written == 3.0F && components == 0;
        })));
    SystemDescriptor writer;
    writer.id = writer_id;
    writer.phase = TickPhase::PrePhysics;
    writer.writes = {transform};
    writer.parallel = true;
    STAR_CHECK(world.registerSystem(std::move(writer), std::make_unique<TestSystem>([&](SystemContext &ctx) noexcept {
                                        const auto queried =
                                            ctx.each<Transform>([&](ObjectHandle object, Transform &value) noexcept {
                                                value.position.x = 3.0F;
                                                writer_ok =
                                                    ctx.queueAddComponent(object, scene_test::Position{9}).has_value();
                                            });
                                        writer_ok = writer_ok && queried.has_value();
                                    })));
    SystemDescriptor physics;
    physics.id = physics_id;
    physics.phase = TickPhase::Physics;
    physics.reads = {position.id};
    STAR_CHECK(world.registerSystem(std::move(physics), std::make_unique<TestSystem>([&](SystemContext &ctx) noexcept {
                                        const auto visible = ctx.each<const scene_test::Position>(
                                            [&](ObjectHandle, const auto &value) noexcept {
                                                if (value.value == 9 && ctx.getDeltaTime() == 0.25F) {
                                                    ++steps;
                                                }
                                            });
                                        if (!visible) {
                                            steps = -100;
                                        }
                                    })));

    STAR_CHECK(world.configureFixedStep(0.25F, 2));
    STAR_CHECK(world.beginPlay());
    STAR_CHECK(world.tick(1.0F));
    STAR_CHECK(writer_ok && reader_ok);
    STAR_CHECK(steps == 2);
    STAR_CHECK(scene.findWorldTransform(*handle)->matrix.transformPoint({}).x == 3.0F);
}

class TickingObject final : public star::GameObject {
  public:
    TickingObject(int id, std::array<int, 8> &log, std::size_t &count) noexcept : m_id(id), m_log(log), m_count(count) {
        setTickEnabled(true);
    }

  private:
    void onTick(float) noexcept override { m_log[m_count++] = m_id; }
    int m_id;
    std::array<int, 8> &m_log;
    std::size_t &m_count;
};

STAR_TEST(worldRunsObjectPrerequisitesAndRejectsCycles) {
    using namespace star;
    std::array<int, 8> log{};
    std::size_t count = 0;
    World world;
    const auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    const auto second = scene.queueSpawn("Second", std::make_unique<TickingObject>(2, log, count));
    const auto first = scene.queueSpawn("First", std::make_unique<TickingObject>(1, log, count));
    STAR_CHECK(first && second && world.beginPlay());
    auto *first_object = scene.findObject(scene.resolve(*first));
    auto *second_object = scene.findObject(scene.resolve(*second));
    STAR_CHECK(second_object->addTickPrerequisite(*first_object));
    STAR_CHECK(world.tick(0));
    STAR_CHECK(count == 2 && log[0] == 1 && log[1] == 2);
    STAR_CHECK(first_object->addTickPrerequisite(*second_object));
    const auto failed = world.tick(0);
    STAR_CHECK(!failed && failed.error() == SceneError::ScheduleCycle && count == 2);
}

} // namespace

namespace {

constexpr auto persisted_scene = R"yaml(
StarFile: Scene
Version: 1
Scene: {Name: Forest}
GameObjects:
  - Guid: "00000000000000000000000000000003"
    Order: 2
    Name: Second
    Components:
      - {Type: "star::Hierarchy", parent: "00000000000000000000000000000001", sibling_index: 1}
  - Guid: "00000000000000000000000000000001"
    Order: 0
    Name: Root
    Components:
      - {Type: "star::Transform", position: [2.5, 0, 0], FutureField: 10}
      - {Type: "game::FutureComponent", Version: 3, future: "kept"}
  - Guid: "00000000000000000000000000000002"
    Order: 1
    Name: First
    Type: "game::FutureObject"
    Properties: {modified: true}
    Components:
      - {Type: "star::Hierarchy", parent: "00000000000000000000000000000001", sibling_index: 0}
)yaml";

STAR_TEST(sceneYamlRoundTripsHierarchyAndUnknownArchiveData) {
    using namespace star;
    using namespace star::serialization;
    World world;
    const auto root_guid = Guid::parse("00000000000000000000000000000001");
    const auto first_guid = Guid::parse("00000000000000000000000000000002");
    STAR_CHECK(root_guid && first_guid);
    const auto strict = loadSceneYaml(world, persisted_scene, LoadPolicy::Strict);
    STAR_CHECK(!strict && strict.error().code == ArchiveErrorCode::UnknownField);
    const auto loaded = loadSceneYaml(world, persisted_scene);
    STAR_CHECK(loaded && loaded->diagnostics.size() >= 3);
    const auto *root = loaded->scene->findObject(*root_guid);
    const auto *child = loaded->scene->findObject(*first_guid);
    STAR_CHECK(root != nullptr && child != nullptr && child->getParent() == root);
    STAR_CHECK(loaded->scene->findHierarchy(root->getHandle())->first_child == child->getHandle());
    STAR_CHECK(child->getWorldTransform().matrix.transformPoint({}).x == 2.5F);

    const auto saved = saveSceneYaml(*loaded->scene);
    STAR_CHECK(saved);
    STAR_CHECK(saved->contains("FutureField") && saved->contains("game::FutureComponent") &&
               saved->contains("game::FutureObject") && saved->contains("modified") && saved->contains("Forest"));
    const auto reloaded = loadSceneYaml(world, *saved);
    STAR_CHECK(reloaded);
    const auto resaved = saveSceneYaml(*reloaded->scene);
    STAR_CHECK(resaved && *resaved == *saved);
}

STAR_TEST(prefabInstantiatesFreshGuidsAndAppliesOverrides) {
    using namespace star;
    using namespace star::serialization;
    World world;
    const auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    const auto parent = scene.createObject("Parent");
    const auto child = scene.createObject("Child");
    STAR_CHECK(parent && child && scene.queueSetParent(*child, *parent, false) && scene.commitCommands());
    const auto prefab = savePrefabYaml(scene, *parent);
    STAR_CHECK(prefab);
    const auto source_root = scene.findObject(*parent)->getGuid();
    const auto prefab_asset = Guid::generate();
    const auto unsupported =
        instantiatePrefabYaml(scene, *prefab + "Future: ignored\n", prefab_asset, {}, LoadPolicy::Strict);
    STAR_CHECK(!unsupported && unsupported.error().code == ArchiveErrorCode::UnknownField &&
               unsupported.error().path == "/Future");
    const std::array overrides{
        PrefabOverride{source_root, "Name", ArchiveValue{std::string("Instance")}},
        PrefabOverride{
            source_root, "Components/star::Transform/position",
            ArchiveValue{ArchiveValue::Sequence{ArchiveValue{PlainScalar{"8"}}, ArchiveValue{PlainScalar{"0"}},
                                                ArchiveValue{PlainScalar{"0"}}}}},
    };
    const auto first = instantiatePrefabYaml(scene, *prefab, prefab_asset, overrides, LoadPolicy::Strict);
    const auto second = instantiatePrefabYaml(scene, *prefab, prefab_asset);
    STAR_CHECK(first && second && first->root != second->root);
    const auto *instance = scene.findObject(first->root);
    STAR_CHECK(instance->getGuid() != source_root && instance->getName() == "Instance");
    const auto instance_child = scene.findHierarchy(first->root)->first_child;
    STAR_CHECK(scene.findObject(instance_child)->getParent() == instance);
    STAR_CHECK(scene.findWorldTransform(instance_child)->matrix.transformPoint({}).x == 8.0F);
    STAR_CHECK(!savePrefabYaml(scene, first->root));
    const auto saved = saveSceneYaml(scene);
    STAR_CHECK(saved && saved->contains("PrefabInstance") && saved->contains("RootGuidInPrefab"));
}

STAR_TEST(strictSceneArchiveValidatesRootFieldsInYamlAndBinary) {
    using namespace star;
    using namespace star::serialization;
    World world;
    const std::string known = "StarFile: Scene\nVersion: 1\nScene: {Name: Forest}\nGameObjects: []\n";
    STAR_CHECK(loadSceneYaml(world, known, LoadPolicy::Strict));
    const auto source = known + "Future: retained\n";
    const auto rejected = loadSceneYaml(world, source, LoadPolicy::Strict);
    STAR_CHECK(!rejected && rejected.error().code == ArchiveErrorCode::UnknownField &&
               rejected.error().path == "/Future");
    const auto loaded = loadSceneYaml(world, source);
    STAR_CHECK(loaded);
    const auto bytes = saveSceneBinary(*loaded->scene);
    STAR_CHECK(bytes);
    const auto strict_binary = loadSceneBinary(world, *bytes, LoadPolicy::Strict);
    STAR_CHECK(!strict_binary && strict_binary.error().path == "/Future");
    STAR_CHECK(loadSceneBinary(world, *bytes));
}

STAR_TEST(staticGameModulesUseTheSharedDescriptorValidationAndLifecycle) {
    using namespace star;
    World world;
    const GameModuleDescriptor module{game_module_abi_version, reflect::ModuleId{121}, "Static fixture", {}, {}};
    auto incompatible = module;
    incompatible.abi_version += 1;
    const auto rejected = world.registerStaticGameModule(incompatible);
    STAR_CHECK(!rejected && rejected.error() == GameModuleError::IncompatibleAbi);
    const auto registered = world.registerStaticGameModule(module);
    STAR_CHECK(registered && *registered == module.id);
    const auto duplicate = world.registerStaticGameModule(module);
    STAR_CHECK(!duplicate && duplicate.error() == GameModuleError::AlreadyLoaded);
    STAR_CHECK(world.unloadGameModule(module.id));
    STAR_CHECK(world.registerStaticGameModule(module));
    STAR_CHECK(world.unloadGameModule(module.id));
}

STAR_TEST(sceneYamlRejectsMalformedReferencesWithoutChangingExistingScenes) {
    using namespace star;
    World world;
    const auto scene = world.createScene();
    STAR_CHECK(scene && (*scene)->createObject("Existing"));
    const auto failed = loadSceneYaml(world, R"yaml(
StarFile: Scene
Version: 1
GameObjects:
  - Guid: "00000000000000000000000000000001"
    Name: Cycle
    Components:
      - {Type: "star::Hierarchy", parent: "00000000000000000000000000000001"}
)yaml");
    STAR_CHECK(!failed && (*scene)->getObjectCount() == 1);
}

} // namespace

STAR_TEST(staticRenderSnapshotResolvesAssetsAndBakesWorldTransforms) {
    using namespace star;
    struct TemporaryModel {
        std::filesystem::path path =
            std::filesystem::temp_directory_path() / ("star-scene-" + Guid::generate().toString() + ".smdl");
        ~TemporaryModel() {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } file;

    StaticModelAsset model;
    model.textures.push_back({TextureColorSpace::Color, {{1, 1, {255, 255, 255, 255}}}});
    auto &part = model.parts.emplace_back();
    part.vertices = {{{0, 0, 0}, {0, 0, 1}, {}}, {{1, 0, 0}, {0, 0, 1}, {}}, {{0, 1, 0}, {0, 0, 1}, {}}};
    part.indices = {0, 1, 2};
    part.material.emplace().base_color_texture = 0;
    const auto bytes = writeModelAsset(model).value();
    {
        std::ofstream output(file.path, std::ios::binary);
        output.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        output.close();
        STAR_CHECK(output.good());
    }

    World world;
    auto &scene = *world.createScene().value();
    const auto root = scene.createObject("Root").value();
    const auto mirrored = scene.createObject("Mirrored").value();
    const auto filtered = scene.createObject("Filtered").value();
    scene.findComponent<Transform>(root)->position.x = 3;
    scene.findComponent<Transform>(mirrored)->scale.x = -2;
    STAR_CHECK(scene.queueSetParent(mirrored, root, false));
    const auto mesh_id = Guid::generate();
    const MeshRenderer original{mesh_id, {}, true, 1};
    const MeshRenderer reflection{mesh_id, {}, false, 1};
    const MeshRenderer hidden{Guid::generate(), {}, true, 2};
    STAR_CHECK(scene.queueAddComponent(root, componentTypeId<MeshRenderer>(), &original));
    STAR_CHECK(scene.queueAddComponent(mirrored, componentTypeId<MeshRenderer>(), &reflection));
    STAR_CHECK(scene.queueAddComponent(filtered, componentTypeId<MeshRenderer>(), &hidden));
    STAR_CHECK(scene.commitCommands());

    AssetManager assets;
    const auto missing = extractStaticRenderSnapshot(scene, assets, 1);
    STAR_CHECK(!missing && missing.error().code == StaticRenderErrorCode::AssetLoadFailed);
    STAR_CHECK(assets.registerAsset<StaticModelAsset>(mesh_id, file.path));
    const auto snapshot = extractStaticRenderSnapshot(scene, assets, 1).value();
    STAR_CHECK(snapshot.model.parts.size() == 2);
    STAR_CHECK(snapshot.model.textures.size() == 1);
    const auto mirrored_part = snapshot.shadow_casters.front() ? 1u : 0u;
    const auto &geometry = snapshot.model.parts[mirrored_part];
    STAR_CHECK(geometry.vertices.at(1).position.x == 1.0F);
    STAR_CHECK(geometry.vertices.at(1).normal.z == 1.0F);
    STAR_CHECK(geometry.indices == std::vector<std::uint32_t>({0, 2, 1}));
    STAR_CHECK(geometry.material->base_color_texture == 0);

    STAR_CHECK(scene.queueDestroy(mirrored));
    STAR_CHECK(extractStaticRenderSnapshot(scene, assets, 1).value().model.parts.size() == 1);
}

namespace {

struct SnapshotFixture {
    star::StaticModelAsset model;
    std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("star-scene-" + star::Guid::generate().toString() + ".smdl");
    ~SnapshotFixture() {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

    star::Guid write() {
        auto &part = model.parts.emplace_back();
        part.vertices = {{{0, 0, 0}, {0, 0, 1}, {}}, {{1, 0, 0}, {0, 0, 1}, {}}, {{0, 1, 0}, {0, 0, 1}, {}}};
        part.indices = {0, 1, 2};
        const auto bytes = star::writeModelAsset(model).value();
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        output.close();
        return star::Guid::generate();
    }
};

bool closeTo(float left, float right) { return std::abs(left - right) < 1e-5F; }

bool closeTo(star::math::Vec3 left, star::math::Vec3 right) {
    return closeTo(left.x, right.x) && closeTo(left.y, right.y) && closeTo(left.z, right.z);
}

} // namespace

STAR_TEST(staticRenderSnapshotCarriesCamerasLightsAndBounds) {
    using namespace star;
    SnapshotFixture fixture;
    const auto mesh_id = fixture.write();

    World world;
    auto &scene = *world.createScene().value();
    const auto mesh = scene.createObject("Mesh").value();
    const MeshRenderer renderer{mesh_id, {}, true, 1};
    STAR_CHECK(scene.queueAddComponent(mesh, componentTypeId<MeshRenderer>(), &renderer));

    const auto camera_object = scene.createObject("Camera").value();
    const Camera camera{0.9F, 0.2F, 90.0F};
    STAR_CHECK(scene.queueAddComponent(camera_object, componentTypeId<Camera>(), &camera));
    auto *camera_transform = scene.findComponent<Transform>(camera_object);
    camera_transform->position = {4.0F, 3.0F, 2.0F};

    const auto sun_object = scene.createObject("Sun").value();
    const Light sun{true, {1.0F, 0.95F, 0.9F}, 2.5F, 1.0F};
    STAR_CHECK(scene.queueAddComponent(sun_object, componentTypeId<Light>(), &sun));
    const auto sun_rotation = math::Quaternion::fromAxisAngle({1.0F, 0.0F, 0.0F}, math::pi * 0.5F);
    scene.findComponent<Transform>(sun_object)->rotation = sun_rotation;

    const auto lamp = scene.createObject("Lamp").value();
    const Light point{{}, {0.2F, 0.4F, 1.0F}, 12.0F, 6.0F};
    STAR_CHECK(scene.queueAddComponent(lamp, componentTypeId<Light>(), &point));
    scene.findComponent<Transform>(lamp)->position = {1.0F, 2.0F, 3.0F};

    STAR_CHECK(scene.commitCommands());
    AssetManager assets;
    STAR_CHECK(assets.registerAsset<StaticModelAsset>(mesh_id, fixture.path));

    const auto snapshot = extractStaticRenderSnapshot(scene, assets).value();
    STAR_CHECK(snapshot.cameras.size() == 1);
    const auto &entry = snapshot.cameras.front();
    STAR_CHECK(closeTo(entry.vertical_fov, 0.9F));
    STAR_CHECK(closeTo(entry.near_plane, 0.2F));
    STAR_CHECK(closeTo(entry.far_plane, 90.0F));
    STAR_CHECK(closeTo(entry.world.columns[3].x, 4.0F));
    STAR_CHECK(closeTo(entry.world.columns[3].y, 3.0F));
    STAR_CHECK(closeTo(entry.world.columns[3].z, 2.0F));

    STAR_CHECK(snapshot.directional_light.has_value());
    STAR_CHECK(
        closeTo(snapshot.directional_light->direction, math::normalize(sun_rotation.rotate({0.0F, 0.0F, 1.0F}))));
    STAR_CHECK(closeTo(snapshot.directional_light->intensity, 2.5F));

    STAR_CHECK(snapshot.point_lights.size() == 1);
    STAR_CHECK(closeTo(snapshot.point_lights.front().position, {1.0F, 2.0F, 3.0F}));
    STAR_CHECK(closeTo(snapshot.point_lights.front().range, 6.0F));

    STAR_CHECK(closeTo(snapshot.bounds.center, {0.5F, 0.5F, 0.0F}));
    STAR_CHECK(closeTo(snapshot.bounds.radius, std::sqrt(2.0F) * 0.5F));
}

STAR_TEST(staticRenderSnapshotCapsPointLights) {
    using namespace star;
    SnapshotFixture fixture;
    const auto mesh_id = fixture.write();
    World world;
    auto &scene = *world.createScene().value();
    const auto mesh = scene.createObject("Mesh").value();
    const MeshRenderer renderer{mesh_id, {}, true, 1};
    STAR_CHECK(scene.queueAddComponent(mesh, componentTypeId<MeshRenderer>(), &renderer));
    const Light point{};
    for (std::size_t index = 0; index < renderer::kMaxRenderPointLights + 3; ++index) {
        const auto lamp = scene.createObject("Lamp").value();
        STAR_CHECK(scene.queueAddComponent(lamp, componentTypeId<Light>(), &point));
    }
    STAR_CHECK(scene.commitCommands());
    AssetManager assets;
    STAR_CHECK(assets.registerAsset<StaticModelAsset>(mesh_id, fixture.path));
    const auto snapshot = extractStaticRenderSnapshot(scene, assets).value();
    STAR_CHECK(snapshot.point_lights.size() == renderer::kMaxRenderPointLights);
}

STAR_TEST(staticRenderSnapshotRejectsInvalidCameraAndLight) {
    using namespace star;
    SnapshotFixture fixture;
    const auto mesh_id = fixture.write();
    World world;
    auto &scene = *world.createScene().value();
    const auto mesh = scene.createObject("Mesh").value();
    const MeshRenderer renderer{mesh_id, {}, true, 1};
    STAR_CHECK(scene.queueAddComponent(mesh, componentTypeId<MeshRenderer>(), &renderer));
    const auto camera_object = scene.createObject("Camera").value();
    const Camera camera{0.0F, 0.1F, 10.0F};
    STAR_CHECK(scene.queueAddComponent(camera_object, componentTypeId<Camera>(), &camera));
    STAR_CHECK(scene.commitCommands());
    AssetManager assets;
    STAR_CHECK(assets.registerAsset<StaticModelAsset>(mesh_id, fixture.path));
    const auto invalid_camera = extractStaticRenderSnapshot(scene, assets);
    STAR_CHECK(!invalid_camera && invalid_camera.error().code == StaticRenderErrorCode::InvalidCamera);

    STAR_CHECK(scene.queueRemoveComponent(camera_object, componentTypeId<Camera>()));
    const auto lamp = scene.createObject("Lamp").value();
    const Light invalid_light{{}, {1.0F, 1.0F, 1.0F}, 1.0F, 0.0F};
    STAR_CHECK(scene.queueAddComponent(lamp, componentTypeId<Light>(), &invalid_light));
    STAR_CHECK(scene.commitCommands());
    const auto invalid_lighting = extractStaticRenderSnapshot(scene, assets);
    STAR_CHECK(!invalid_lighting && invalid_lighting.error().code == StaticRenderErrorCode::InvalidLight);
}

STAR_TEST(staticRenderSnapshotAppliesInstanceMaterials) {
    using namespace star;
    SnapshotFixture fixture;
    const auto mesh_id = fixture.write();
    const auto material_id = Guid::generate();
    const auto material_path =
        std::filesystem::temp_directory_path() / ("star-scene-" + Guid::generate().toString() + ".mat");
    {
        std::ofstream material(material_path, std::ios::binary);
        material << "Type: star::Material\n"
                    "Version: 1\n"
                    "Properties:\n"
                    "  Shader: "
                 << Guid::generate().toString()
                 << "\n"
                    "  Parameters:\n"
                    "    BaseColor: [0.2, 0.4, 0.6, 0.5]\n"
                    "    Metallic: 0.75\n"
                    "    Roughness: 0.15\n"
                    "  RenderState:\n"
                    "    Blend: Transparent\n"
                    "    Shading: Lit\n"
                    "    DoubleSided: false\n"
                    "    DepthTest: true\n";
        STAR_CHECK(material.good());
    }

    World world;
    auto &scene = *world.createScene().value();
    const auto mesh = scene.createObject("Mesh").value();
    const MeshRenderer renderer{mesh_id, {material_id}, true, 1};
    STAR_CHECK(scene.queueAddComponent(mesh, componentTypeId<MeshRenderer>(), &renderer));
    STAR_CHECK(scene.commitCommands());

    AssetManager assets;
    STAR_CHECK(assets.registerAsset<StaticModelAsset>(mesh_id, fixture.path));
    STAR_CHECK(assets.registerAsset<MaterialAsset>(material_id, material_path));

    const auto snapshot = extractStaticRenderSnapshot(scene, assets).value();
    STAR_CHECK(snapshot.model.parts.size() == 1);
    const auto &material = snapshot.model.parts.front().material;
    STAR_CHECK(material.has_value());
    STAR_CHECK((material->base_color == std::array<float, 4>{0.2F, 0.4F, 0.6F, 0.5F}));
    STAR_CHECK(material->metallic == 0.75F);
    STAR_CHECK(material->roughness == 0.15F);
    STAR_CHECK(material->blend == MaterialBlendMode::Transparent);

    const auto mismatch = scene.findComponent<MeshRenderer>(mesh);
    STAR_CHECK(mismatch != nullptr);
    star::World second_world;
    auto &second_scene = *second_world.createScene().value();
    const auto second_mesh = second_scene.createObject("Mesh").value();
    const MeshRenderer conflicting{mesh_id, {material_id, material_id}, true, 1};
    STAR_CHECK(second_scene.queueAddComponent(second_mesh, componentTypeId<MeshRenderer>(), &conflicting));
    STAR_CHECK(second_scene.commitCommands());
    const auto invalid = extractStaticRenderSnapshot(second_scene, assets);
    STAR_CHECK(!invalid && invalid.error().code == StaticRenderErrorCode::InvalidMaterial);

    std::error_code error;
    std::filesystem::remove(material_path, error);
}

STAR_TEST(staticRenderSnapshotResolvesMaterialTexturesAndStates) {
    using namespace star;
    SnapshotFixture fixture;
    const auto mesh_id = fixture.write();
    const auto material_id = Guid::generate();
    const auto texture_id = Guid::generate();
    const auto material_path =
        std::filesystem::temp_directory_path() / ("star-scene-" + Guid::generate().toString() + ".mat");
    const auto texture_path =
        std::filesystem::temp_directory_path() / ("star-scene-" + Guid::generate().toString() + ".stex");
    {
        const TextureAsset texture{TextureColorSpace::Color, {{1, 1, {200, 40, 10, 255}}}};
        const auto bytes = writeTextureAsset(texture).value();
        std::ofstream output(texture_path, std::ios::binary);
        output.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        STAR_CHECK(output.good());
    }
    const auto write_material = [&](std::string_view depth_test) {
        std::ofstream material(material_path, std::ios::binary);
        material << "Type: star::Material\n"
                    "Version: 1\n"
                    "Properties:\n"
                    "  Shader: "
                 << Guid::generate().toString()
                 << "\n"
                    "  Parameters:\n"
                    "    BaseColor: [1, 1, 1, 1]\n"
                    "    BaseColorTexture: "
                 << texture_id.toString()
                 << "\n"
                    "    MetallicRoughnessTexture: "
                 << texture_id.toString()
                 << "\n"
                    "  RenderState:\n"
                    "    Blend: Opaque\n"
                    "    Shading: Unlit\n"
                    "    DoubleSided: true\n"
                    "    DepthTest: "
                 << depth_test << "\n";
        STAR_CHECK(material.good());
    };
    write_material("true");

    World world;
    auto &scene = *world.createScene().value();
    const auto mesh = scene.createObject("Mesh").value();
    const MeshRenderer renderer{mesh_id, {material_id}, true, 1};
    STAR_CHECK(scene.queueAddComponent(mesh, componentTypeId<MeshRenderer>(), &renderer));
    STAR_CHECK(scene.commitCommands());

    AssetManager assets;
    STAR_CHECK(assets.registerAsset<StaticModelAsset>(mesh_id, fixture.path));
    STAR_CHECK(assets.registerAsset<MaterialAsset>(material_id, material_path));
    STAR_CHECK(assets.registerAsset<TextureAsset>(texture_id, texture_path));

    const auto snapshot = extractStaticRenderSnapshot(scene, assets).value();
    STAR_CHECK(snapshot.model.parts.size() == 1);
    STAR_CHECK(snapshot.model.textures.size() == 1);
    const auto &material = snapshot.model.parts.front().material;
    STAR_CHECK(material.has_value());
    STAR_CHECK(material->shading == MaterialShadingModel::Unlit);
    STAR_CHECK(material->double_sided);
    STAR_CHECK(material->base_color_texture == 0);
    STAR_CHECK(material->metallic_roughness_texture == 0);

    // Loaded assets are cached by GUID, so an invalid depth state needs its own asset.
    const auto bad_material_id = Guid::generate();
    const auto bad_material_path =
        std::filesystem::temp_directory_path() / ("star-scene-" + Guid::generate().toString() + ".mat");
    {
        std::ofstream material(bad_material_path, std::ios::binary);
        material << "Type: star::Material\n"
                    "Version: 1\n"
                    "Properties:\n"
                    "  Shader: "
                 << Guid::generate().toString()
                 << "\n"
                    "  Parameters:\n"
                    "    BaseColor: [1, 1, 1, 1]\n"
                    "  RenderState:\n"
                    "    Blend: Opaque\n"
                    "    Shading: Lit\n"
                    "    DoubleSided: false\n"
                    "    DepthTest: false\n";
        STAR_CHECK(material.good());
    }
    const auto bad_mesh = scene.createObject("BadMesh").value();
    const MeshRenderer bad_renderer{mesh_id, {bad_material_id}, true, 1};
    STAR_CHECK(scene.queueAddComponent(bad_mesh, componentTypeId<MeshRenderer>(), &bad_renderer));
    STAR_CHECK(scene.commitCommands());
    STAR_CHECK(assets.registerAsset<MaterialAsset>(bad_material_id, bad_material_path));
    const auto rejected = extractStaticRenderSnapshot(scene, assets);
    STAR_CHECK(!rejected && rejected.error().code == StaticRenderErrorCode::InvalidMaterial);

    std::error_code error;
    std::filesystem::remove(material_path, error);
    std::filesystem::remove(bad_material_path, error);
    std::filesystem::remove(texture_path, error);
}

STAR_TEST(spriteSnapshotBakesSpritesAndTilemapCells) {
    using namespace star;
    struct MapFiles {
        Guid tilemap = Guid::generate();
        std::filesystem::path directory = std::filesystem::temp_directory_path() / Guid::generate().toString();
        ~MapFiles() {
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        }
    } files;
    STAR_CHECK(std::filesystem::create_directory(files.directory));
    AssetManager tile_assets;
    World world;
    auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    const auto sprite_object = scene.createObject("Sprite");
    const auto map_object = scene.createObject("Map");
    STAR_CHECK(sprite_object && map_object);
    const Guid atlas = Guid::generate();
    SpriteRenderer2D sprite;
    sprite.atlas = atlas;
    sprite.size = {2.0F, 1.0F};
    sprite.pivot = {0.0F, 0.0F};
    sprite.uv_min = {0.25F, 0.25F};
    sprite.uv_max = {0.5F, 0.5F};
    sprite.layer = 3;
    sprite.order = 4;
    sprite.sort_by_y = true;
    scene.findComponent<Transform>(*sprite_object)->position = {1.0F, 2.0F, 0.0F};
    STAR_CHECK(scene.queueAddComponent(*sprite_object, componentTypeId<SpriteRenderer2D>(), &sprite));
    STAR_CHECK(scene.commitCommands());

    const auto baked_scene = buildSpriteScene(scene);
    STAR_CHECK(baked_scene && baked_scene->sprites.size() == 1 && baked_scene->sort_by_y);
    const auto &baked = baked_scene->sprites.front();
    STAR_CHECK(baked.atlas == atlas);
    STAR_CHECK(std::abs(baked.sprite.position.x - 1.0F) < 1e-5F && std::abs(baked.sprite.position.y - 2.0F) < 1e-5F);
    STAR_CHECK(std::abs(baked.sprite.size.x - 2.0F) < 1e-5F && std::abs(baked.sprite.size.y - 1.0F) < 1e-5F);
    STAR_CHECK(baked.sprite.layer == 3 && baked.sprite.order == 4);
    STAR_CHECK(std::abs(baked.sprite.style.uv.minimum.x - 0.25F) < 1e-5F);

    TilesetAsset tileset;
    tileset.atlas = atlas;
    tileset.width = 64;
    tileset.height = 64;
    tileset.tiles.push_back({"ground", {0, 0, 32, 32}, 0xffffffffU, true});
    const auto tileset_document = writeTileset(tileset);
    STAR_CHECK(tileset_document);
    const auto tileset_yaml = serialization::writeYaml(*tileset_document);
    STAR_CHECK(tileset_yaml);
    {
        std::ofstream file(files.directory / "level.tileset", std::ios::binary);
        file << *tileset_yaml;
        STAR_CHECK(file.good());
    }
    TilemapAsset tilemap;
    tilemap.tileset = "level.tileset";
    tilemap.width = 2;
    tilemap.height = 2;
    tilemap.layers.push_back({"ground", {1, 0, 0, 1}});
    const auto tilemap_document = writeTilemap(tilemap);
    STAR_CHECK(tilemap_document);
    const auto tilemap_yaml = serialization::writeYaml(*tilemap_document);
    STAR_CHECK(tilemap_yaml);
    {
        std::ofstream file(files.directory / (files.tilemap.toString() + ".tilemap"), std::ios::binary);
        file << *tilemap_yaml;
        STAR_CHECK(file.good());
    }
    const TilemapRenderer2D renderer{.tilemap = files.tilemap, .tile_size = 2.0F, .layer = 1};
    scene.findComponent<Transform>(*map_object)->position = {10.0F, 5.0F, 0.0F};
    STAR_CHECK(scene.queueAddComponent(*map_object, componentTypeId<TilemapRenderer2D>(), &renderer));
    STAR_CHECK(scene.commitCommands());
    mountTilemap(tile_assets, files.directory, files.tilemap, tilemap, tileset);
    world.setAssetManager(&tile_assets);
    const auto from_pak = buildSpriteScene(scene);
    STAR_CHECK(from_pak && from_pak->sprites.size() == 3);
    const auto mapped = buildSpriteScene(scene, files.directory);
    STAR_CHECK(mapped && mapped->sprites.size() == 3);
    const auto &first = mapped->sprites[1].sprite;
    const auto &second = mapped->sprites[2].sprite;
    STAR_CHECK(std::abs(first.position.x - 10.0F) < 1e-5F && std::abs(first.position.y - 3.0F) < 1e-5F);
    STAR_CHECK(std::abs(first.size.x - 2.0F) < 1e-5F);
    STAR_CHECK(std::abs(second.position.x - 12.0F) < 1e-5F && std::abs(second.position.y - 1.0F) < 1e-5F);
    STAR_CHECK(std::abs(first.style.uv.maximum.x - 0.5F) < 1e-5F);
}
