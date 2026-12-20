#include "test_support.hpp"

#include "asset/texture_asset.hpp"
#include "editor/command.hpp"
#include "editor/document.hpp"
#include "editor/project.hpp"
#include "editor/project_cook.hpp"
#if defined(STAR_WITH_PROJECT_COOK)
#include "editor/prefab.hpp"
#endif
#include "editor/sprite_atlas_editor.hpp"
#include "editor/texture_preview.hpp"
#include "scene/components.hpp"
#include "scene/scene_archive.hpp"
#include "scene/world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>

#ifdef STAR_GAME_MODULE_PATH
#include "fixtures/game-module/game_module_fixture.hpp"
#if defined(__linux__)
#include <dlfcn.h>
#endif
#endif

namespace {

[[nodiscard]] std::filesystem::path temp_scene_path(std::string_view name) {
    const auto directory = std::filesystem::temp_directory_path() / "star-editor-tests";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    return directory / (std::string(name) + ".scene");
}

} // namespace

STAR_TEST(documentCreatesObjectsWithUndoAndRedo) {
    auto created = star::editor::EditorDocument::createEmpty("Test");
    STAR_CHECK(created);
    std::shared_ptr<star::editor::EditorDocument> document = *created;
    STAR_CHECK(document->getScene().getObjectCount() == 0);

    document->execute(std::make_unique<star::editor::CreateObjectCommand>("Object"));
    STAR_CHECK(document->getScene().getObjectCount() == 1);
    STAR_CHECK(document->canUndo());

    STAR_CHECK(document->undo());
    STAR_CHECK(document->getScene().getObjectCount() == 0);
    STAR_CHECK(document->canRedo());

    STAR_CHECK(document->redo());
    STAR_CHECK(document->getScene().getObjectCount() == 1);
}

STAR_TEST(editorReservesNamesAcrossCreationRenameAndDuplication) {
    using namespace star::editor;
    auto document = EditorDocument::createEmpty("Names").value();
    auto &scene = document->getScene();
    document->execute(std::make_unique<CreateObjectCommand>("Object"));
    document->execute(std::make_unique<CreateObjectCommand>("Object"));
    const auto second = document->findSelected()->getGuid();
    STAR_CHECK(scene.findObjectByName("Object (1)") == document->findSelected());
    document->execute(std::make_unique<InsertSubtreeCommand>(second));
    const auto copy = document->findSelected()->getGuid();
    STAR_CHECK(scene.findObjectByName("Object (2)") == document->findSelected());
    document->execute(std::make_unique<RenameObjectCommand>(copy, "Object"));
    STAR_CHECK(scene.findObjectByName("Object (2)") == scene.findObject(copy));
    document->execute(std::make_unique<RenameObjectCommand>(second, "Other"));
    document->execute(std::make_unique<RenameObjectCommand>(copy, "Other"));
    STAR_CHECK(scene.findObjectByName("Other (1)") == scene.findObject(copy));
    STAR_CHECK(document->undo() && scene.findObjectByName("Object (2)") == scene.findObject(copy));
    STAR_CHECK(document->redo() && scene.findObjectByName("Other (1)") == scene.findObject(copy));
}

STAR_TEST(documentEditsTransformPropertiesThroughCommands) {
    auto created = star::editor::EditorDocument::createEmpty("Test");
    STAR_CHECK(created);
    std::shared_ptr<star::editor::EditorDocument> document = *created;
    document->execute(std::make_unique<star::editor::CreateObjectCommand>("Object"));

    const star::GameObject *object = document->findSelected();
    STAR_CHECK(object != nullptr);
    const star::Guid guid = object->getGuid();
    const auto component = star::componentTypeId<star::Transform>();

    document->execute(std::make_unique<star::editor::SetPropertyCommand>(
        guid, component, std::vector<std::string>{"position", "x"}, "2.5"));
    const auto *transform = document->getScene().findComponent<star::Transform>(object->getHandle());
    STAR_CHECK(transform != nullptr);
    STAR_CHECK(std::abs(transform->position.x - 2.5F) < 0.001F);

    STAR_CHECK(document->undo());
    const auto *restored = document->getScene().findComponent<star::Transform>(object->getHandle());
    STAR_CHECK(restored != nullptr && std::abs(restored->position.x) < 0.001F);

    STAR_CHECK(document->redo());
    const auto *again = document->getScene().findComponent<star::Transform>(object->getHandle());
    STAR_CHECK(again != nullptr && std::abs(again->position.x - 2.5F) < 0.001F);
}

STAR_TEST(batchFieldsAndHierarchyRoundTripAsSingleEdits) {
    using namespace star;
    using namespace star::editor;
    auto document = EditorDocument::createEmpty("Selection").value();
    auto &scene = document->getScene();
    const auto a = *scene.createObject("Parent");
    const auto b = *scene.createObject("Child");
    const auto first = scene.findObject(a)->getGuid();
    const auto second = scene.findObject(b)->getGuid();
    document->select(first, false);
    document->select(second, true);
    const auto transform = componentTypeId<Transform>();
    auto batch = std::make_unique<BatchCommand>();
    for (auto id : document->getSelection()) {
        batch->add(std::make_unique<SetPropertyCommand>(id, transform, std::vector<std::string>{"position", "x"}, "4"));
    }
    document->execute(std::move(batch));
    STAR_CHECK(scene.findObject(a)->getTransform().position.x == 4 &&
               scene.findObject(b)->getTransform().position.x == 4);
    STAR_CHECK(document->undo() && !document->canUndo());
    STAR_CHECK(scene.findObject(a)->getTransform().position.x == 0 &&
               scene.findObject(b)->getTransform().position.x == 0);
    STAR_CHECK(document->redo());
    document->execute(std::make_unique<EditFieldCommand>(first, transform, "position"));
    STAR_CHECK(scene.findObject(a)->getTransform().position.x == 0 && document->undo());
    document->execute(std::make_unique<ReparentCommand>(second, first));
    STAR_CHECK(scene.findObject(b)->getParent() == scene.findObject(a));
    STAR_CHECK(scene.findObject(b)->getTransform().position.x == 0);
    STAR_CHECK(!ReparentCommand(first, second).execute(*document));
    document->execute(std::make_unique<InsertSubtreeCommand>(first));
    const auto copy = document->findSelected()->getGuid();
    STAR_CHECK(copy != first && scene.getObjectCount() == 4);
    STAR_CHECK(scene.findObjectByName("Parent (1)") == scene.findObject(copy));
    STAR_CHECK(scene.findObjectByName("Child (1)") != nullptr);
    STAR_CHECK(document->undo() && scene.getObjectCount() == 2);
    STAR_CHECK(document->redo() && scene.findObject(copy) && scene.getObjectCount() == 4);
    STAR_CHECK(document->undo() && document->undo() && !scene.findObject(b)->getParent());
    STAR_CHECK(scene.findObject(b)->getTransform().position.x == 4);
    BatchCommand failed;
    failed.add(std::make_unique<EditFieldCommand>(second, transform, "position"));
    failed.add(std::make_unique<EditFieldCommand>(first, transform, "missing"));
    STAR_CHECK(!failed.execute(*document) && scene.findObject(b)->getTransform().position.x == 4);
}

STAR_TEST(arrayFieldsValidateGuidsAndUndo) {
    using namespace star;
    using namespace star::editor;
    using namespace star::serialization;
    auto document = EditorDocument::createEmpty("Array").value();
    auto &scene = document->getScene();
    const auto handle = *scene.createObject("Mesh");
    const auto object = scene.findObject(handle)->getGuid();
    const auto mesh = componentTypeId<MeshRenderer>();
    document->execute(std::make_unique<AddComponentCommand>(object, mesh));
    const auto material = Guid::generate();
    const ArchiveValue list{ArchiveValue::Sequence{ArchiveValue{material.toString()}}};
    document->execute(std::make_unique<EditFieldCommand>(object, mesh, "materials", list));
    STAR_CHECK(scene.findComponent<MeshRenderer>(handle)->materials == std::vector{material});
    const ArchiveValue invalid{ArchiveValue::Sequence{ArchiveValue{std::string("broken")}}};
    STAR_CHECK(!EditFieldCommand(object, mesh, "materials", invalid).execute(*document));
    STAR_CHECK(scene.findComponent<MeshRenderer>(handle)->materials == std::vector{material});
    STAR_CHECK(document->undo() && scene.findComponent<MeshRenderer>(handle)->materials.empty());
}

STAR_TEST(documentEditsReflectedMotionWithUndo) {
    using namespace star;
    using namespace star::editor;
    auto document = EditorDocument::createEmpty("Physics").value();
    document->execute(std::make_unique<CreateObjectCommand>("Crate"));
    const auto *object = document->findSelected();
    STAR_CHECK(object);
    const auto guid = object->getGuid();
    const auto type = componentTypeId<RigidBody3D>();
    document->execute(std::make_unique<AddComponentCommand>(guid, type));
    const auto *body = object->tryGetComponent<RigidBody3D>();
    STAR_CHECK(body && body->motion == RigidBodyMotion::Static);
    document->execute(std::make_unique<SetPropertyCommand>(guid, type, std::vector<std::string>{"motion"}, "Dynamic"));
    STAR_CHECK(body->motion == RigidBodyMotion::Dynamic);
    document->execute(std::make_unique<SetPropertyCommand>(guid, type, std::vector<std::string>{"motion"}, "Unknown"));
    STAR_CHECK(body->motion == RigidBodyMotion::Dynamic);
    STAR_CHECK(document->undo() && body->motion == RigidBodyMotion::Static);
    STAR_CHECK(document->redo() && body->motion == RigidBodyMotion::Dynamic);
}

STAR_TEST(documentAddsComponentsWithoutDuplicatingThem) {
    using namespace star;
    using namespace star::editor;
    auto document = EditorDocument::createEmpty("Component Editing").value();
    document->execute(std::make_unique<CreateObjectCommand>("Object"));
    const auto *object = document->findSelected();
    STAR_CHECK(object);
    const auto guid = object->getGuid();
    const auto handle = object->getHandle();
    const auto camera_id = componentTypeId<Camera>();
    const auto path = temp_scene_path(Guid::generate().toString());
    STAR_CHECK(document->save(path));

    document->execute(std::make_unique<AddComponentCommand>(guid, camera_id));
    const auto *camera = document->getScene().findComponent<Camera>(handle);
    STAR_CHECK(camera && camera->near_plane == Camera{}.near_plane && document->isDirty());
    document->execute(std::make_unique<AddComponentCommand>(guid, camera_id));
    document->execute(std::make_unique<AddComponentCommand>(guid, componentTypeId<Transform>()));
    STAR_CHECK(document->undo() && document->getScene().findComponent<Camera>(handle) == nullptr);
    STAR_CHECK(document->getScene().findComponent<Transform>(handle));
    STAR_CHECK(document->redo() && document->getScene().findComponent<Camera>(handle));

    STAR_CHECK(document->save());
    const auto reopened = EditorDocument::open(path);
    STAR_CHECK(reopened);
    const auto *saved = (*reopened)->getScene().findObject(guid);
    STAR_CHECK(saved && saved->tryGetComponent<Camera>());
    std::filesystem::remove(path);
}

STAR_TEST(documentRemovesComponentsAndRestoresEditedValues) {
    using namespace star;
    using namespace star::editor;
    auto document = EditorDocument::createEmpty("Remove").value();
    document->execute(std::make_unique<CreateObjectCommand>("Object"));
    auto *object = document->findSelected();
    STAR_CHECK(object);
    const auto guid = object->getGuid();
    const auto camera = componentTypeId<Camera>();
    document->execute(std::make_unique<AddComponentCommand>(guid, camera));
    object->tryGetComponent<Camera>()->near_plane = 1.25F;
    document->execute(std::make_unique<RemoveComponentCommand>(guid, camera));
    STAR_CHECK(!object->tryGetComponent<Camera>());
    document->execute(std::make_unique<RemoveComponentCommand>(guid, camera));
    document->execute(std::make_unique<RemoveComponentCommand>(guid, componentTypeId<Transform>()));
    STAR_CHECK(object->tryGetComponent<Transform>());
    STAR_CHECK(document->undo() && object->tryGetComponent<Camera>());
    STAR_CHECK(object->tryGetComponent<Camera>()->near_plane == 1.25F);
    STAR_CHECK(document->redo() && !object->tryGetComponent<Camera>());
}

STAR_TEST(documentPlacesModelWithStableIdentityAndUndo) {
    using namespace star;
    using namespace star::editor;
    auto document = EditorDocument::createEmpty("Model Placement").value();
    MeshRenderer mesh;
    mesh.mesh = Guid::generate();
    const math::Vec3 position{3.0F, 0, -2.0F};
    document->execute(std::make_unique<CreateObjectCommand>("Model", mesh, position));
    const auto *object = document->findSelected();
    STAR_CHECK(object);
    const auto guid = object->getGuid();
    STAR_CHECK(object->getName() == "Model" && object->getTransform().position == position);
    const auto *placed = object->tryGetComponent<MeshRenderer>();
    STAR_CHECK(placed && placed->mesh == mesh.mesh);
    STAR_CHECK(document->undo() && document->getScene().findObject(guid) == nullptr);
    STAR_CHECK(document->redo());
    object = document->findSelected();
    STAR_CHECK(object && object->getGuid() == guid && object->getTransform().position == position);
    STAR_CHECK(object->tryGetComponent<MeshRenderer>()->mesh == mesh.mesh);
}

STAR_TEST(documentRenamesAndDeletesWithRestore) {
    auto created = star::editor::EditorDocument::createEmpty("Test");
    STAR_CHECK(created);
    std::shared_ptr<star::editor::EditorDocument> document = *created;
    document->execute(std::make_unique<star::editor::CreateObjectCommand>("Original"));
    const star::GameObject *object = document->findSelected();
    STAR_CHECK(object != nullptr);
    const star::Guid guid = object->getGuid();

    document->execute(std::make_unique<star::editor::RenameObjectCommand>(guid, "Renamed"));
    const star::GameObject *renamed = document->getScene().findObject(guid);
    STAR_CHECK(renamed != nullptr && renamed->getName() == "Renamed");
    STAR_CHECK(document->undo());
    const star::GameObject *restored_name = document->getScene().findObject(guid);
    STAR_CHECK(restored_name != nullptr && restored_name->getName() == "Original");

    document->execute(std::make_unique<star::editor::DeleteObjectCommand>(guid));
    STAR_CHECK(document->getScene().getObjectCount() == 0);
    STAR_CHECK(document->undo());
    STAR_CHECK(document->getScene().getObjectCount() == 1);
    STAR_CHECK(document->getScene().findObject(guid) != nullptr);
}

STAR_TEST(documentSavesAndReopensSceneFiles) {
    auto created = star::editor::EditorDocument::createEmpty("RoundTrip");
    STAR_CHECK(created);
    std::shared_ptr<star::editor::EditorDocument> document = *created;
    document->execute(std::make_unique<star::editor::CreateObjectCommand>("First"));
    const star::GameObject *object = document->findSelected();
    STAR_CHECK(object != nullptr);
    const star::Guid guid = object->getGuid();
    document->execute(std::make_unique<star::editor::SetPropertyCommand>(
        guid, star::componentTypeId<star::Transform>(), std::vector<std::string>{"position", "y"}, "3.0"));

    const std::filesystem::path path = temp_scene_path("round-trip");
    STAR_CHECK(document->save(path));
    STAR_CHECK(!document->isDirty());
    STAR_CHECK(std::filesystem::exists(path));

    auto reopened = star::editor::EditorDocument::open(path);
    STAR_CHECK(reopened);
    const star::Scene &scene = (*reopened)->getScene();
    STAR_CHECK(scene.getObjectCount() == 1);
    const star::GameObject *loaded = scene.findObject(guid);
    STAR_CHECK(loaded != nullptr && loaded->getName() == "First");
    const auto *transform = scene.findComponent<star::Transform>(loaded->getHandle());
    STAR_CHECK(transform != nullptr && std::abs(transform->position.y - 3.0F) < 0.001F);

    document->execute(std::make_unique<star::editor::RenameObjectCommand>(guid, "Second"));
    const auto blocked_path = temp_scene_path(star::Guid::generate().toString());
    STAR_CHECK(std::filesystem::create_directory(blocked_path));
    STAR_CHECK(!document->save(blocked_path));
    STAR_CHECK(document->isDirty());
    STAR_CHECK(document->getPath() == path);
    STAR_CHECK(std::filesystem::is_directory(blocked_path));
    auto unchanged = star::editor::EditorDocument::open(path);
    STAR_CHECK(unchanged && (*unchanged)->getScene().findObject(guid)->getName() == "First");
    STAR_CHECK(document->save());
    auto replaced = star::editor::EditorDocument::open(path);
    STAR_CHECK(replaced && (*replaced)->getScene().findObject(guid)->getName() == "Second");
    std::filesystem::remove(blocked_path);
    std::filesystem::remove(path);
}

STAR_TEST(documentAppliesWorldTransformToChildAsOneUndoableCommand) {
    using namespace star;
    using namespace star::editor;
    auto document = EditorDocument::createEmpty("Transform").value();
    auto &scene = document->getScene();
    auto *parent = scene.findObject(scene.createObject("Parent").value());
    auto *child = scene.findObject(scene.createObject("Child").value());
    STAR_CHECK(parent && child);
    parent->setTransform({.position = {2, 0, 0}, .rotation = {}, .scale = {2, 3, 4}});
    STAR_CHECK(scene.queueSetParent(child->getHandle(), parent->getHandle(), false) && scene.commitCommands());
    auto next_world = child->getWorldTransform().matrix;
    next_world.columns[3].x += 2.0F;
    const auto local = scene.localTransformForWorld(child->getHandle(), next_world);
    STAR_CHECK(local && local->position.x == 1.0F);
    document->execute(std::make_unique<SetTransformCommand>(child->getGuid(), *local));
    STAR_CHECK(scene.commitCommands() && child->getWorldTransform().matrix.columns[3].x == 4.0F);
    STAR_CHECK(document->undo() && scene.commitCommands() && child->getWorldTransform().matrix.columns[3].x == 2.0F);
    STAR_CHECK(document->redo() && scene.commitCommands() && child->getWorldTransform().matrix.columns[3].x == 4.0F);
    const auto child_guid = child->getGuid();
    document->execute(std::make_unique<DeleteObjectCommand>(child_guid));
    STAR_CHECK(scene.findObject(child_guid) == nullptr);
    STAR_CHECK(document->undo());
    child = scene.findObject(child_guid);
    STAR_CHECK(child && child->getParent() == parent && child->getWorldTransform().matrix.columns[3].x == 4.0F);
    parent->setTransform({.position = {}, .rotation = {}, .scale = {0, 1, 1}});
    const auto singular = scene.localTransformForWorld(child->getHandle(), next_world);
    STAR_CHECK(!singular && singular.error() == SceneError::IncompatibleTransform);
}

STAR_TEST(projectSettingsRoundTripWithoutDroppingUnknownData) {
    using namespace star::editor;
    const auto path = temp_scene_path(star::Guid::generate().toString()).replace_extension(".starproject");
    {
        std::ofstream file(path);
        file << R"yaml(StarFile: Project
Version: 1
Name: Example
EngineVersion: "0.1.0"
GameVersion: "2.5.3"
Modules: ["Build/Game.so"]
StartupScene: "Content/Start.scene"
AlwaysCook: ["00000000000000000000000000000002"]
FutureSetting: {Mode: retained}
)yaml";
        file.close();
        STAR_CHECK(file.good());
    }
    auto project = EditorProject::open(path);
    STAR_CHECK(project);
    STAR_CHECK((*project)->getSettings().name == "Example");
    STAR_CHECK((*project)->getSettings().game_version == "2.5.3");
    STAR_CHECK((*project)->getSettings().modules.size() == 1);
    STAR_CHECK((*project)->getSettings().always_cook ==
               std::vector{*star::Guid::parse("00000000000000000000000000000002")});
    STAR_CHECK((*project)->resolve((*project)->getSettings().modules.front()) == path.parent_path() / "Build/Game.so");
    auto edited = (*project)->getSettings();
    edited.engine_version = "99.0.0";
    STAR_CHECK((*project)->save(edited));
    STAR_CHECK((*project)->hasVersionMismatch());
    edited.engine_version.clear();
    edited.startup_scene = "invalid.txt";
    STAR_CHECK(!(*project)->save(edited));
    STAR_CHECK((*project)->getSettings().startup_scene == "Content/Start.scene");
    edited.startup_scene = "Content/Next.scene";
    edited.name = "Renamed";
    STAR_CHECK((*project)->save(edited));
    STAR_CHECK(!(*project)->hasVersionMismatch());
    STAR_CHECK((*project)->getSettings().engine_version == EditorProject::engineVersion());
    auto reopened = EditorProject::open(path);
    STAR_CHECK(reopened && (*reopened)->getSettings().name == "Renamed");
    STAR_CHECK((*reopened)->getSettings().always_cook == edited.always_cook);
    STAR_CHECK((*reopened)->resolve((*reopened)->getSettings().startup_scene) ==
               path.parent_path() / "Content/Next.scene");
    std::ifstream saved(path);
    const std::string text(std::istreambuf_iterator<char>{saved}, {});
    STAR_CHECK(text.find("FutureSetting") != std::string::npos);
    saved.close();
    std::filesystem::remove(path);
}

#if defined(STAR_WITH_PROJECT_COOK)
STAR_TEST(prefabOverridesApplyRevertAndSurviveAssetMoves) {
    using namespace star;
    using namespace star::editor;
    auto document = EditorDocument::createEmpty("Prefabs").value();
    auto &scene = document->getScene();
    const auto root = *scene.createObject("Root");
    const auto content = temp_scene_path(Guid::generate().toString()).replace_extension() / "Content";
    const auto path = content / "root.prefab";
    const auto id = createPrefabAsset(scene, root, path);
    STAR_CHECK(id && !createPrefabAsset(scene, root, path));
    const auto base = inspectPrefab(scene.getWorld(), path);
    STAR_CHECK(base && base->link.asset == *id);
    const auto insert = [&] {
        document->execute(std::make_unique<InsertSubtreeCommand>(base->text, *id));
        return document->findSelected()->getGuid();
    };
    const auto a = insert();
    const auto b = insert();
    const auto c = insert();
    STAR_CHECK(scene.findObjectByName("Root (1)") == scene.findObject(a));
    STAR_CHECK(scene.findObjectByName("Root (3)") == scene.findObject(c));
    const auto transform = componentTypeId<Transform>();
    const auto change = [&](Guid object, const char *value) {
        document->execute(
            std::make_unique<SetPropertyCommand>(object, transform, std::vector<std::string>{"position", "x"}, value));
    };
    const auto x = [&](Guid object) { return scene.findObject(object)->getTransform().position.x; };
    change(a, "3");
    change(b, "9");
    STAR_CHECK(x(a) == 3 && x(b) == 9 && x(c) == 0);
    const auto value = serialization::captureObject(*scene.findComponentType(transform),
                                                    scene.findComponent(scene.findObject(a)->getHandle(), transform));
    STAR_CHECK(value);
    document->execute(
        std::make_unique<ApplyPrefabFieldCommand>(*base, transform, "position", value->fields.at("position")));
    STAR_CHECK(x(a) == 3 && x(b) == 9 && x(c) == 3);
    STAR_CHECK(document->undo() && x(c) == 0 && x(b) == 9);
    STAR_CHECK(document->redo() && x(c) == 3);
    const auto updated = inspectPrefab(scene.getWorld(), path);
    STAR_CHECK(updated);
    document->execute(std::make_unique<EditFieldCommand>(b, transform, "position",
                                                         updated->components.at(transform).fields.at("position")));
    STAR_CHECK(x(b) == 3 && document->undo() && x(b) == 9);
    document->execute(std::make_unique<DeleteObjectCommand>(a));
    STAR_CHECK(!scene.findObject(a) && document->undo() && x(a) == 3);
    std::filesystem::create_directories(content / "moved");
    const auto moved = content / "moved/renamed.prefab";
    std::filesystem::rename(path, moved);
    std::filesystem::rename(content / "root.prefab.meta", content / "moved/renamed.prefab.meta");
    STAR_CHECK(document->save(content / "start.scene"));
    const auto opened = EditorDocument::open(content / "start.scene");
    STAR_CHECK(opened);
    auto &loaded = (*opened)->getScene();
    const auto *instance = loaded.findObject(b);
    STAR_CHECK(instance && instance->getTransform().position.x == 9);
    const auto link = prefabLink(loaded, instance->getHandle());
    STAR_CHECK(link && link->asset == *id);
    const auto yaml = saveSceneYaml(loaded);
    STAR_CHECK(yaml && yaml->contains("Components/star::Transform/position"));
    std::filesystem::remove_all(content.parent_path());
}

STAR_TEST(projectCookPlansContentRootsAndRejectsMissingReferences) {
    using namespace star;
    using namespace star::asset_pipeline;
    using namespace star::editor;
    const auto root = temp_scene_path(Guid::generate().toString()).replace_extension();
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove_all(root, ignored);
        }
    } cleanup{root};
    const auto content = root / "Content";
    std::filesystem::create_directories(content);
    const auto path = root / "game.starproject";
    const Guid scene = Guid::generate();
    const Guid extra = Guid::generate();
    const auto write_asset = [&](std::string_view filename, Guid guid, std::string importer,
                                 std::string_view bytes = "source") {
        const auto source = content / filename;
        std::ofstream(source, std::ios::binary) << bytes;
        const auto meta = writeAssetMeta({guid, std::move(importer), 1, {}, {}, {}});
        STAR_CHECK(meta);
        auto sidecar = source;
        sidecar += ".meta";
        std::ofstream(sidecar) << *meta;
    };
    write_asset("start.scene", scene, "Scene");
    write_asset("extra.mat", extra, "Material");
    std::ofstream(path)
        << "StarFile: Project\nVersion: 1\nName: Test\nStartupScene: Content/start.scene\nAlwaysCook: [\""
        << extra.toString() << "\"]\n";
    const auto project = EditorProject::open(path);
    STAR_CHECK(project);
    const CookDependencyScanner scanner = [](Guid, const AssetLocation &, const AssetMeta &) {
        return std::vector<CookReference>{};
    };
    const auto planned = planProjectCook(**project, scanner);
    STAR_CHECK(planned && planned->reachable.size() == 2 && planned->reachable.contains(scene) &&
               planned->reachable.contains(extra));
    auto settings = (*project)->getSettings();
    settings.always_cook = {Guid::generate()};
    STAR_CHECK((*project)->save(settings));
    const auto missing = planProjectCook(**project, scanner);
    STAR_CHECK(!missing && missing.error().code == CookPlanErrorCode::MissingRequiredAsset &&
               missing.error().source == path && missing.error().field == "/AlwaysCook/0");
    settings.startup_scene = "../start.scene";
    STAR_CHECK((*project)->save(settings));
    const auto outside = planProjectCook(**project, scanner);
    STAR_CHECK(!outside && outside.error().code == CookPlanErrorCode::MissingStartupScene &&
               outside.error().source == path);

    const Guid object = Guid::generate();
    const auto scene_text =
        "StarFile: Scene\nVersion: 1\nGameObjects:\n  - Guid: \"" + object.toString() +
        "\"\n    Name: Sprite\n    Components:\n      - Type: star::SpriteRenderer2D\n        atlas: \"" +
        extra.toString() + "\"\n";
    write_asset("start.scene", scene, "Scene", scene_text);
    std::filesystem::remove(content / "extra.mat.meta");
    settings.startup_scene = "Content/start.scene";
    settings.always_cook.clear();
    STAR_CHECK((*project)->save(settings));
    const auto absent = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(!absent && absent.error().code == CookPlanErrorCode::MissingRequiredAsset &&
               absent.error().asset == scene && absent.error().object == object && absent.error().target == extra);

    const std::array<unsigned char, 21> pixel{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 24, 32, 1, 2, 3};
    write_asset("extra.tga", extra, "star::TextureImporter",
                {reinterpret_cast<const char *>(pixel.data()), pixel.size()});
    write_asset("unused.custom", Guid::generate(), "UnimplementedImporter");
    const auto cooked = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(cooked && cooked->assets.size() == 2 && cooked->plan.unreferenced.size() == 1);
    STAR_CHECK(cooked->plan.reachable.at(scene).dependencies == std::vector{extra});
    World world;
    STAR_CHECK(loadSceneBinary(world, cooked->assets.at(scene).bytes, serialization::LoadPolicy::Strict));
    const auto texture = readTextureAsset(cooked->assets.at(extra).bytes);
    STAR_CHECK(texture && texture->mips.size() == 1);
    const auto repeated = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(repeated && repeated->assets.at(extra).bytes == cooked->assets.at(extra).bytes);

    const Guid prefab = Guid::generate();
    const Guid prefab_root = Guid::generate();
    write_asset("sprite.prefab", prefab, "Prefab",
                "StarFile: Prefab\nVersion: 1\nGameObjects:\n  - Guid: \"" + prefab_root.toString() +
                    "\"\n    Name: Prefab sprite\n");
    write_asset("start.scene", scene, "Scene",
                scene_text + "    PrefabInstance:\n      Prefab: \"" + prefab.toString() +
                    "\"\n      RootGuidInPrefab: \"" + prefab_root.toString() + "\"\n      Overrides: []\n");
    const auto with_prefab = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(with_prefab && with_prefab->assets.at(prefab).type == "Prefab");
    const auto target = world.createScene();
    STAR_CHECK(target);
    const auto instance = instantiatePrefabBinary(**target, with_prefab->assets.at(prefab).bytes, prefab);
    STAR_CHECK(instance);
    const auto references = findAssetReferences(**project, **target, prefab);
    STAR_CHECK(references && std::ranges::find(*references, "start.scene") != references->end());
    STAR_CHECK(!moveAsset(**project, prefab, "../outside.prefab"));
    STAR_CHECK(!moveAsset(**project, prefab, "sprite.prefab"));
    std::filesystem::create_directory(content / "props");
    STAR_CHECK(moveAsset(**project, prefab, "props/moved.prefab"));
    const auto moved = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(moved && moved->plan.reachable.at(prefab).location.source == "props/moved.prefab");
    const auto preview = reimportAsset(**project, world, extra);
    STAR_CHECK(preview && preview->bytes == cooked->assets.at(extra).bytes);
    STAR_CHECK(moveAsset(**project, prefab, "sprite.prefab"));
    const Guid nested = Guid::generate();
    const auto nested_source = [&](Guid target_id) {
        return "StarFile: Prefab\nVersion: 1\nGameObjects:\n  - Guid: \"" + prefab_root.toString() +
               "\"\n    Name: Parent\n  - Guid: \"" + Guid::generate().toString() +
               "\"\n    Name: Child\n    Components:\n      - {Type: \"star::Hierarchy\", parent: \"" +
               prefab_root.toString() + "\", sibling_index: 0}\n    PrefabInstance:\n      Prefab: \"" +
               target_id.toString() + "\"\n      RootGuidInPrefab: \"" + prefab_root.toString() +
               "\"\n      Overrides: []\n";
    };
    write_asset("sprite.prefab", prefab, "Prefab", nested_source(nested));
    write_asset("nested.prefab", nested, "Prefab",
                "StarFile: Prefab\nVersion: 1\nGameObjects:\n  - Guid: \"" + prefab_root.toString() +
                    "\"\n    Name: Nested\n");
    const auto tree = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(tree && tree->plan.reachable.at(prefab).dependencies == std::vector{nested});
    write_asset("nested.prefab", nested, "Prefab", nested_source(prefab));
    const auto cycle = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(!cycle && cycle.error().field == "/PrefabInstance/Cycle");
    const auto wrong_target = scene_text + "    PrefabInstance:\n      Prefab: \"" + extra.toString() +
                              "\"\n      RootGuidInPrefab: \"" + prefab_root.toString() + "\"\n      Overrides: []\n";
    write_asset("start.scene", scene, "Scene", wrong_target);
    const auto mismatch = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(!mismatch && mismatch.error().target == extra && mismatch.error().object == object);

    const auto map = Guid::generate();
    const auto palette = Guid::generate();
    write_asset("start.scene", scene, "Scene",
                "StarFile: Scene\nVersion: 1\nGameObjects:\n  - Guid: \"" + object.toString() +
                "\"\n    Name: Ground\n    Components:\n      - Type: star::TilemapRenderer2D\n        tilemap: \"" +
                map.toString() + "\"\n");
    write_asset("level.tileset", palette, "Tileset",
                "Type: Tileset\nVersion: 1\nProperties:\n  Atlas: \"" + extra.toString() +
                "\"\n  Width: 1\n  Height: 1\n  Tiles: [{Name: Rock, Rect: [0, 0, 1, 1], Solid: true}]\n");
    const auto level = [](int cell) {
        return "Type: Tilemap\nVersion: 1\nProperties:\n  Tileset: level.tileset\n  Width: 1\n  Height: 1\n"
               "  Layers: [{Name: Floor, Rows: [[" + std::to_string(cell) + "]]}]\n";
    };
    write_asset("ground.tilemap", map, "Tilemap", level(1));
    const auto terrain = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(terrain && terrain->assets.size() == 4);
    STAR_CHECK(terrain->plan.reachable.at(map).dependencies == std::vector{palette});
    STAR_CHECK(terrain->plan.reachable.at(palette).dependencies == std::vector{extra});
    write_asset("ground.tilemap", map, "Tilemap", level(2));
    const auto invalid = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(!invalid && invalid.error().field == "/Layers/Rows");
    const auto graph = Guid::generate();
    write_asset("start.scene", scene, "Scene", scene_text);
    settings.always_cook = {graph};
    STAR_CHECK((*project)->save(settings));
    write_asset("motion.animgraph", graph, "AnimationGraph",
                "Type: AnimationGraph\nVersion: 1\nProperties:\n  Initial: 0\n  States: [{Name: Idle, Clip: \"" +
                    extra.toString() + "\"}]\n");
    const auto wrong_clip = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(!wrong_clip && wrong_clip.error().target == extra &&
               wrong_clip.error().field.contains("expected AnimationClip"));

    const auto base = Guid::generate();
    const auto surface = Guid::generate();
    write_asset("base.mat", base, "Material",
                "Type: star::Material\nProperties:\n  Shader: 6cab949113d24a3db5bb89eadb57769b\n"
                "  Parameters: {Metallic: 0.25, Roughness: 0.5}\n");
    write_asset("surface.mat", surface, "MaterialInstance",
                "Type: star::MaterialInstance\nProperties:\n  Parent: \"" + base.toString() +
                "\"\n  Overrides: {Roughness: 0.75, BaseColorTexture: \"" + extra.toString() + "\"}\n");
    settings.always_cook = {surface};
    STAR_CHECK((*project)->save(settings));
    const auto materials = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(materials && materials->assets.at(surface).type == "Material");
    STAR_CHECK(materials->plan.reachable.at(surface).dependencies.size() == 2);
    const auto flattened = serialization::readBinary(materials->assets.at(surface).bytes);
    STAR_CHECK(flattened);
    const auto resolved = readMaterial(*flattened, serialization::LoadPolicy::Strict).and_then(resolveMaterial);
    STAR_CHECK(resolved && resolved->metallic == 0.25F && resolved->roughness == 0.75F &&
               resolved->base_color_texture == extra);
    write_asset("surface.mat", surface, "MaterialInstance",
                "Type: star::MaterialInstance\nProperties:\n  Parent: \"" + extra.toString() + "\"\n");
    const auto bad_parent = cookProjectAssets(**project, CookPlatform::Windows);
    STAR_CHECK(!bad_parent && bad_parent.error().target == extra && bad_parent.error().field == "/Parent");
}
#endif

#ifdef STAR_GAME_MODULE_PATH
namespace {

void writeGameScene(const std::filesystem::path &path) {
    {
        std::ofstream file(path);
        file << R"yaml(StarFile: Scene
Version: 1
GameObjects:
  - Guid: "00000000000000000000000000000001"
    Name: Actor
    Type: "game_fixture::Actor"
    Components:
      - {Type: "game_fixture::Score", value: 5, future_field: retained}
      - {Type: "future::Unknown", future_value: 99}
)yaml";
        file.close();
        STAR_CHECK(file.good());
    }
}

} // namespace

STAR_TEST(documentAddsComponentsRegisteredByGameModules) {
    using namespace star;
    using namespace star::editor;
    const auto path = temp_scene_path(Guid::generate().toString());
    writeGameScene(path);
    const auto opened = EditorDocument::open(path, STAR_GAME_MODULE_PATH);
    STAR_CHECK(opened);
    auto &document = **opened;
    document.execute(std::make_unique<CreateObjectCommand>("Object"));
    const auto *object = document.findSelected();
    STAR_CHECK(object);
    const auto score_id = componentTypeId<game_fixture::Score>();
    const auto types = document.getScene().getRegisteredComponentTypes();
    STAR_CHECK(std::ranges::find(types, score_id) != types.end());
    STAR_CHECK(object->tryGetComponent<game_fixture::Score>() == nullptr);
    document.execute(std::make_unique<AddComponentCommand>(object->getGuid(), score_id));
    const auto *score = object->tryGetComponent<game_fixture::Score>();
    STAR_CHECK(score && score->value == game_fixture::Score{}.value);
    STAR_CHECK(document.undo() && object->tryGetComponent<game_fixture::Score>() == nullptr);
    STAR_CHECK(document.redo() && object->tryGetComponent<game_fixture::Score>());
    std::filesystem::remove(path);
}

STAR_TEST(documentCreatesRegisteredObjectsAndRestoresRemovedGameComponents) {
    using namespace star;
    using namespace star::editor;
    using game_fixture::Score;
    const auto path = temp_scene_path(Guid::generate().toString());
    auto document =
        EditorDocument::createEmptyWithModules("Actors", std::array{std::filesystem::path(STAR_GAME_MODULE_PATH)})
            .value();
    auto &scene = document->getScene();
    const auto names = scene.getWorld().getRegisteredGameObjectNames();
    STAR_CHECK(names.size() == 1 && names.front() == game_fixture::object_type);
    document->execute(std::make_unique<CreateObjectCommand>("Missing", Guid{}, "unknown::Actor"));
    STAR_CHECK(!document->canUndo() && scene.getObjectCount() == 0);
    document->execute(std::make_unique<CreateObjectCommand>("Hero", Guid{}, names.front()));
    STAR_CHECK(document->findSelected());
    const Guid guid = document->findSelected()->getGuid();
    STAR_CHECK(document->undo() && !scene.findObject(guid));
    STAR_CHECK(document->redo() && scene.findObject(guid));
    document->execute(std::make_unique<AddComponentCommand>(guid, componentTypeId<Score>()));
    scene.findObject(guid)->tryGetComponent<Score>()->value = 41;
    document->execute(std::make_unique<RemoveComponentCommand>(guid, componentTypeId<Score>()));
    STAR_CHECK(!scene.findObject(guid)->tryGetComponent<Score>());
    STAR_CHECK(document->reloadGameModule(STAR_GAME_MODULE_PATH, path.parent_path() / "Recovery"));
    STAR_CHECK(document->undo());
    const auto *hero = document->getScene().findObject(guid);
    STAR_CHECK(hero && hero->tryGetComponent<Score>() && hero->tryGetComponent<Score>()->value == 41);
    STAR_CHECK(document->save(path));
    auto reopened = EditorDocument::open(path, STAR_GAME_MODULE_PATH).value();
    const auto *saved = reopened->getScene().findObject(guid);
    STAR_CHECK(saved && saved->tryGetComponent<Score>() && saved->tryGetComponent<Score>()->value == 42);
    std::filesystem::remove(path);
}

STAR_TEST(playCopyRunsIndependentGameObjectsAndKeepsEditorState) {
    using namespace star;
    using namespace star::editor;
    const auto path = temp_scene_path(Guid::generate().toString());
    writeGameScene(path);
    auto opened = EditorDocument::open(path, STAR_GAME_MODULE_PATH);
    STAR_CHECK(opened);
    auto &document = **opened;
    const auto guid = *Guid::parse("00000000000000000000000000000001");
    document.select(guid, false);
    document.execute(std::make_unique<RenameObjectCommand>(guid, "Unsaved"));
    STAR_CHECK(document.findSelected()->tryGetComponent<game_fixture::Score>()->value == 6);
    auto created = document.createPlayCopy();
    STAR_CHECK(created);
    auto &play = **created;
    World &world = play.getScene().getWorld();
    STAR_CHECK(world.isPlaying() && !document.getScene().getWorld().isPlaying());
    STAR_CHECK(play.findSelected() != document.findSelected());
    STAR_CHECK(play.findSelected()->getGuid() == guid && play.findSelected()->getName() == "Unsaved");
    const int starting_score = play.findSelected()->tryGetComponent<game_fixture::Score>()->value;
    STAR_CHECK(world.tick(1.0F / 60.0F));
    STAR_CHECK(play.findSelected()->tryGetComponent<game_fixture::Score>()->value == starting_score + 110);
    STAR_CHECK(document.findSelected()->tryGetComponent<game_fixture::Score>()->value == 6);
    const auto yaml = saveSceneYaml(play.getScene());
    STAR_CHECK(yaml && yaml->find("future_field") != std::string::npos &&
               yaml->find("future::Unknown") != std::string::npos);
    play.execute(std::make_unique<RenameObjectCommand>(guid, "Runtime"));
    created->reset();
    STAR_CHECK(document.isDirty() && document.findSelected()->getName() == "Unsaved");
    STAR_CHECK(document.undo() && document.findSelected()->getName() == "Actor");
    STAR_CHECK(document.redo() && document.findSelected()->getName() == "Unsaved");
    std::filesystem::remove(path);
}

STAR_TEST(reloadsGameModuleAndPreservesDocumentAcrossFailure) {
    using namespace star;
    using namespace star::editor;
    const auto path = temp_scene_path(Guid::generate().toString());
    writeGameScene(path);
    const auto recovery = path.parent_path() / "Recovery";
    auto opened = EditorDocument::open(path, STAR_GAME_MODULE_PATH);
    STAR_CHECK(opened);
    auto &document = **opened;
    const auto guid = *Guid::parse("00000000000000000000000000000001");
    const auto score = componentTypeId<game_fixture::Score>();
    document.select(guid, false);
    document.execute(std::make_unique<RenameObjectCommand>(guid, "Unsaved"));
    document.execute(std::make_unique<SetPropertyCommand>(guid, score, std::vector<std::string>{"value"}, "42"));
    document.execute(std::make_unique<RenameObjectCommand>(guid, "Pending Redo"));
    STAR_CHECK(document.undo() && document.canRedo());
    auto play = document.createPlayCopy().value();
    bool stopped = false;
    const auto stop = [&] {
        play.reset();
        stopped = true;
    };
    STAR_CHECK(!document.reloadGameModule(path, recovery, stop));
    STAR_CHECK(!stopped && play->getScene().getWorld().isPlaying());

    const auto failed = document.reloadGameModule(STAR_FAILING_MODULE_PATH, recovery, stop);
    STAR_CHECK(!failed && failed.error().code == EditorErrorCode::ReloadFailed);
    STAR_CHECK(stopped && !play && !document.isRecovering());
    STAR_CHECK(document.findSelected()->tryGetComponent<game_fixture::Score>()->value == 42);
    STAR_CHECK(document.findSelected()->getName() == "Unsaved" && document.isDirty());
    STAR_CHECK(document.undo() && document.findSelected()->tryGetComponent<game_fixture::Score>()->value == 6);
    STAR_CHECK(document.redo() && document.findSelected()->tryGetComponent<game_fixture::Score>()->value == 42);
    STAR_CHECK(document.canRedo());

    STAR_CHECK(document.reloadGameModule(STAR_RELOAD_MODULE_PATH, recovery));
    STAR_CHECK(document.getGameModulePath() == STAR_RELOAD_MODULE_PATH);
    const auto *migrated = document.findSelected()->tryGetComponent<game_fixture::Score>();
    STAR_CHECK(migrated && migrated->value == 42 && migrated->bonus == 7);
    const auto yaml = saveSceneYaml(document.getScene());
    STAR_CHECK(yaml && yaml->find("future_field") != std::string::npos &&
               yaml->find("future::Unknown") != std::string::npos);
    STAR_CHECK(document.isDirty() && document.findSelected()->getGuid() == guid);
    STAR_CHECK(!document.undo() && document.canUndo() && document.canRedo());
    STAR_CHECK(document.redo() && document.findSelected()->getName() == "Pending Redo");
    auto replay = document.createPlayCopy();
    STAR_CHECK(replay && (*replay)->getScene().getWorld().tick(1.0F / 60.0F));
    STAR_CHECK(document.findSelected()->tryGetComponent<game_fixture::Score>()->value == 42);
    std::ifstream source(path);
    const std::string text(std::istreambuf_iterator<char>{source}, {});
    STAR_CHECK(text.find("Name: Actor") != std::string::npos);
    source.close();
    std::filesystem::remove(path);
}

STAR_TEST(reloadsModuleSetTogetherAndRollsBackAfterSecondModuleFails) {
    using namespace star;
    using namespace star::editor;
    using game_fixture::AuxiliaryScore;
    using game_fixture::Score;
    const std::array<std::filesystem::path, 2> original{STAR_GAME_MODULE_PATH, STAR_AUXILIARY_MODULE_PATH};
    auto document = EditorDocument::createEmptyWithModules("Module Set", original).value();
    auto &scene = document->getScene();
    const auto object = *scene.createObject("Editable");
    const auto guid = scene.findObject(object)->getGuid();
    document->select(guid, false);
    const Score score{17};
    const AuxiliaryScore auxiliary{29};
    STAR_CHECK(scene.queueAddComponent(object, componentTypeId<Score>(), &score));
    STAR_CHECK(scene.queueAddComponent(object, componentTypeId<AuxiliaryScore>(), &auxiliary));
    STAR_CHECK(scene.commitCommands());
    document->execute(std::make_unique<RenameObjectCommand>(guid, "Unsaved"));
    const auto recovery = temp_scene_path(Guid::generate().toString()).replace_extension();
    auto play = document->createPlayCopy().value();
    const auto stop = [&] { play.reset(); };
    const std::array<std::filesystem::path, 2> duplicate{STAR_GAME_MODULE_PATH, STAR_RELOAD_MODULE_PATH};
    STAR_CHECK(!document->reloadGameModules(duplicate, recovery, stop) && play);

    const std::array<std::filesystem::path, 2> fails{STAR_RELOAD_MODULE_PATH, STAR_FAILING_AUXILIARY_MODULE_PATH};
    const auto rollback = document->reloadGameModules(fails, recovery, stop);
    STAR_CHECK(!rollback && rollback.error().code == EditorErrorCode::ReloadFailed);
    STAR_CHECK(!play && !document->isRecovering() && document->isDirty());
    STAR_CHECK(std::ranges::equal(document->getGameModulePaths(), original));
    STAR_CHECK(document->findSelected()->tryGetComponent<Score>()->value == 17);
    STAR_CHECK(document->findSelected()->tryGetComponent<AuxiliaryScore>()->value == 29);
    STAR_CHECK(document->findSelected()->getName() == "Unsaved");
    STAR_CHECK(!std::filesystem::exists(recovery));
    const auto next = document->newScene("Second");
    STAR_CHECK(next && std::ranges::equal((*next)->getGameModulePaths(), original));
    STAR_CHECK((*next)->getScene().findComponentType(componentTypeId<Score>()));
    STAR_CHECK((*next)->getScene().findComponentType(componentTypeId<AuxiliaryScore>()));

    const std::array<std::filesystem::path, 2> updated{STAR_RELOAD_MODULE_PATH, STAR_AUXILIARY_MODULE_PATH};
    STAR_CHECK(document->reloadGameModules(updated, recovery));
    STAR_CHECK(std::ranges::equal(document->getGameModulePaths(), updated));
    STAR_CHECK(document->findSelected()->tryGetComponent<Score>()->value == 17);
    STAR_CHECK(document->findSelected()->tryGetComponent<AuxiliaryScore>()->value == 29);
    STAR_CHECK(document->undo() && document->findSelected()->getName() == "Editable");
    auto replay = document->createPlayCopy().value();
    STAR_CHECK(replay->getScene().getWorld().tick(0));
    STAR_CHECK(replay->findSelected()->tryGetComponent<Score>()->value == 117);
    STAR_CHECK(replay->findSelected()->tryGetComponent<AuxiliaryScore>()->value == 29);
}

#if defined(__linux__)
STAR_TEST(reloadRetainsSnapshotWhenBothModuleVersionsFail) {
    using namespace star;
    using namespace star::editor;
    const auto dir = temp_scene_path(Guid::generate().toString()).replace_extension();
    STAR_CHECK(std::filesystem::create_directory(dir));
    const auto module_path = dir / "game.so";
    STAR_CHECK(std::filesystem::copy_file(STAR_GAME_MODULE_PATH, module_path));
    const auto path = dir / "game.scene";
    writeGameScene(path);
    auto document = EditorDocument::open(path, module_path).value();
    const auto guid = *Guid::parse("00000000000000000000000000000001");
    document->select(guid, false);
    document->execute(std::make_unique<RenameObjectCommand>(guid, "Recover Me"));
    std::filesystem::path old_image;
    for (const auto &entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().filename().string().starts_with(".star-module-")) {
            old_image = entry.path();
        }
    }
    STAR_CHECK(!old_image.empty() && std::filesystem::remove(old_image));
    const auto recovery = dir / "Recovery";
    const auto failed = document->reloadGameModule(STAR_FAILING_MODULE_PATH, recovery);
    STAR_CHECK(!failed && failed.error().code == EditorErrorCode::RecoveryRequired);
    STAR_CHECK(document->isRecovering() && !document->save() && !document->createPlayCopy());
    STAR_CHECK(std::filesystem::is_directory(recovery));
    bool snapshot_written = false;
    bool diagnostic_written = false;
    for (const auto &entry : std::filesystem::directory_iterator(recovery)) {
        snapshot_written |= entry.path().extension() == ".snapshot" && entry.file_size() > 0;
        diagnostic_written |= entry.path().extension() == ".log" && entry.file_size() > 0;
    }
    STAR_CHECK(snapshot_written && diagnostic_written);
    void *still_loaded = dlopen(old_image.c_str(), RTLD_LAZY | RTLD_NOLOAD);
    if (still_loaded) {
        dlclose(still_loaded);
    }
    STAR_CHECK(!still_loaded);
    STAR_CHECK(document->reloadGameModule(module_path, recovery));
    STAR_CHECK(!document->isRecovering() && document->isDirty());
    STAR_CHECK(document->findSelected()->getName() == "Recover Me" && document->undo());
    STAR_CHECK(document->findSelected()->getName() == "Actor");
    document.reset();
    std::filesystem::remove_all(dir);
}
#endif
#endif

namespace {

constexpr std::string_view atlas_source = R"yaml(
Type: SpriteAtlas
Version: 1
Properties:
  Pages:
    - {Name: main, Texture: 1234567890abcdef1234567890abcdef, Width: 256, Height: 128}
  Regions:
    - {Name: hero, Page: 0, Rect: [0, 0, 32, 48], Pivot: [0.5, 0], Shape: Box, ShapeSize: [16, 24]}
    - {Name: panel, Page: 0, Rect: [32, 0, 64, 32], Border: [8, 4, 8, 4]}
)yaml";

} // namespace

STAR_TEST(editorEditsSpriteAtlasSlicesAndRejectsInconsistentEdits) {
    star::editor::SpriteAtlasEditorModel model;
    STAR_CHECK(!model.isDirty());
    STAR_CHECK(model.open(atlas_source));
    STAR_CHECK(model.regionCount() == 2 && !model.isDirty());

    STAR_CHECK(model.addRegion("coin", {32, 64, 16, 16}));
    STAR_CHECK(model.isDirty() && model.regionCount() == 3);
    STAR_CHECK(!model.addRegion("coin", {0, 0, 8, 8}));
    STAR_CHECK(!model.addRegion("wide", {0, 0, 512, 8}));
    STAR_CHECK(model.regionCount() == 3);

    STAR_CHECK(model.setPivot("coin", {0.0F, 0.5F}));
    STAR_CHECK(!model.setPivot("coin", {2.0F, 0.5F}));
    STAR_CHECK(model.getAtlas().regions[2].pivot[0] == 0.0F);
    STAR_CHECK(model.setBorder("coin", {2, 2, 2, 2}));
    STAR_CHECK(!model.setBorder("coin", {9, 0, 9, 0}));
    STAR_CHECK(model.setPhysics("coin", star::SpritePhysicsShape::Circle, {8.0F, 0.0F}));
    STAR_CHECK(!model.setPhysics("coin", star::SpritePhysicsShape::Box, {0.0F, 0.0F}));
    STAR_CHECK(model.getAtlas().regions[2].physics_shape == star::SpritePhysicsShape::Circle);
    STAR_CHECK(model.setRect("coin", {48, 64, 16, 16}));
    STAR_CHECK(!model.setRect("coin", {250, 64, 16, 16}));
    STAR_CHECK(model.getAtlas().regions[2].rect[0] == 48);

    STAR_CHECK(model.renameRegion("coin", "gem"));
    STAR_CHECK(star::findSpriteRegion(model.getAtlas(), "gem") != nullptr);
    STAR_CHECK(!model.renameRegion("gem", "hero"));
    STAR_CHECK(model.removeRegion("gem"));
    STAR_CHECK(model.regionCount() == 2);
    STAR_CHECK(!model.removeRegion("gem"));
    STAR_CHECK(!model.setPivot("gem", {0.5F, 0.5F}));
    STAR_CHECK(model.getAtlas() == model.getAtlas());

    const auto yaml = model.toYaml();
    STAR_CHECK(yaml);
    star::editor::SpriteAtlasEditorModel reloaded;
    STAR_CHECK(reloaded.open(*yaml));
    STAR_CHECK(reloaded.getAtlas() == model.getAtlas());
    STAR_CHECK(!reloaded.isDirty());
    STAR_CHECK(!model.open("Type: SpriteAtlas\nVersion: 1\nProperties:/n  Pages: []\n"));
}

STAR_TEST(editorDescribesTexturePreviewsWithMipsFormatAndMemory) {
    star::TextureAsset texture;
    texture.format = star::TextureFormat::Bc1;
    texture.usage = star::TextureColorSpace::Color;
    texture.mips.push_back(
        {64, 32, std::vector<std::uint8_t>(star::texturePayloadSize(star::TextureFormat::Bc1, 64, 32))});
    texture.mips.push_back(
        {32, 16, std::vector<std::uint8_t>(star::texturePayloadSize(star::TextureFormat::Bc1, 32, 16))});
    const auto info = star::editor::describeTexture(texture, star::editor::TextureChannel::Alpha);
    STAR_CHECK(info.width == 64 && info.height == 32 && info.mip_count == 2);
    STAR_CHECK(info.format == "BC1" && info.colour_space == "Color");
    STAR_CHECK(info.channel == star::editor::TextureChannel::Alpha && info.channel_name == "A");
    STAR_CHECK(info.resident_bytes == 1024 + 256);
    STAR_CHECK(info.rows.size() == 6 && info.rows.front() == "Size: 64x32");
    STAR_CHECK(info.rows[1] == "Mips: 2" && info.rows[2] == "Format: BC1");

    star::TextureAsset rgba;
    rgba.format = star::TextureFormat::Rgba8;
    rgba.usage = star::TextureColorSpace::Normal;
    rgba.mips.push_back({8, 8, std::vector<std::uint8_t>(8 * 8 * 4)});
    const auto plain = star::editor::describeTexture(rgba);
    STAR_CHECK(plain.format == "RGBA8" && plain.colour_space == "Normal");
    STAR_CHECK(plain.resident_bytes == 256 && plain.mip_count == 1);
    STAR_CHECK(plain.channel_name == "RGBA" && plain.rows[3] == "Colour space: Normal");
}
