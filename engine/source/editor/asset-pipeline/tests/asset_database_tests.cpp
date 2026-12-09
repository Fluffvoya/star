#include "asset-pipeline/asset_database.hpp"
#include "asset-pipeline/cook_plan.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <string_view>

namespace {

using namespace star::asset_pipeline;
namespace fs = std::filesystem;

constexpr std::string_view meta_yaml = R"(
StarFile: Meta
Guid: 9b2d4c6e8f0a1b3c5d7e9f1a2b3c4d5e
Importer: star::GltfImporter
ImporterVersion: 4
Settings:
  Scale: 0.01
EditorLabel: "Test"
SubAssets:
  - {Name: Hero, Type: star::Mesh, Guid: 1f2e3d4c5b6a79881f2e3d4c5b6a7988, FutureField: true}
)";

struct ContentDirectory {
    fs::path root = fs::temp_directory_path() / ("star-asset-tests-" + star::Guid::generate().toString());

    ContentDirectory() { STAR_CHECK(fs::create_directory(root)); }
    ~ContentDirectory() {
        std::error_code error;
        fs::remove_all(root, error);
    }

    void write(const fs::path &name, std::string_view contents) const {
        std::ofstream output(root / name, std::ios::binary);
        output << contents;
        output.close();
        STAR_CHECK(output.good());
    }

    void writeAsset(const fs::path &name, const AssetMeta &meta) const {
        const auto sidecar = writeAssetMeta(meta);
        STAR_CHECK(sidecar);
        auto meta_path = name;
        meta_path += ".meta";
        write(name, "asset");
        write(meta_path, *sidecar);
    }
};

} // namespace

STAR_TEST(asset_meta_round_trips_settings_sub_assets_and_unknown_fields) {
    const auto meta = readAssetMeta(meta_yaml);
    STAR_CHECK(meta.has_value());
    STAR_CHECK(meta->guid.isValid());
    STAR_CHECK(meta->importer == "star::GltfImporter");
    STAR_CHECK(meta->importer_version == 4);
    STAR_CHECK(meta->settings.contains("Scale"));
    STAR_CHECK(meta->extensions.contains("EditorLabel"));
    STAR_CHECK(meta->sub_assets.size() == 1);
    STAR_CHECK(meta->sub_assets.front().extensions.contains("FutureField"));

    const auto yaml = writeAssetMeta(*meta);
    STAR_CHECK(yaml.has_value());
    const auto round_trip = readAssetMeta(*yaml);
    STAR_CHECK(round_trip.has_value());
    STAR_CHECK(*round_trip == *meta);

    auto invalid = *meta;
    invalid.sub_assets.front().guid = invalid.guid;
    const auto duplicate = writeAssetMeta(invalid);
    STAR_CHECK(!duplicate.has_value());
    STAR_CHECK(duplicate.error().code == AssetDatabaseErrorCode::DuplicateGuid);
    STAR_CHECK(!readAssetMeta("StarFile: Scene\n").has_value());
}

STAR_TEST(asset_database_keeps_guids_when_source_and_meta_move_together) {
    ContentDirectory content;
    content.write("hero.glb", "asset");
    content.write("hero.glb.meta", meta_yaml);

    AssetDatabase database;
    STAR_CHECK(database.scan(content.root).has_value());
    const auto *indexed = database.findMeta("hero.glb");
    STAR_CHECK(indexed != nullptr);
    const auto guid = indexed->guid;
    const auto sub_guid = indexed->sub_assets.at(0).guid;
    STAR_CHECK(database.findAsset(guid) != nullptr);
    STAR_CHECK(!database.findAsset(guid)->sub_asset_index);
    STAR_CHECK(database.findAsset(sub_guid) != nullptr);
    STAR_CHECK(database.findAsset(sub_guid)->sub_asset_index == 0);

    fs::create_directory(content.root / "models");
    fs::rename(content.root / "hero.glb", content.root / "models/renamed.glb");
    fs::rename(content.root / "hero.glb.meta", content.root / "models/renamed.glb.meta");
    STAR_CHECK(database.scan(content.root).has_value());
    STAR_CHECK(database.findMeta("hero.glb") == nullptr);
    STAR_CHECK(database.findAsset(guid) != nullptr);
    STAR_CHECK(database.findAsset(guid)->source == fs::path("models/renamed.glb"));
    STAR_CHECK(database.findAsset(sub_guid) != nullptr);
    STAR_CHECK(database.findAsset(sub_guid)->source == fs::path("models/renamed.glb"));
}

STAR_TEST(asset_database_failed_scan_preserves_previous_snapshot) {
    ContentDirectory content;
    content.write("hero.glb", "asset");
    content.write("hero.glb.meta", meta_yaml);
    AssetDatabase database;
    STAR_CHECK(database.scan(content.root).has_value());
    const auto *indexed = database.findMeta("hero.glb");

    content.write("duplicate.glb.meta", meta_yaml);
    const auto orphan = database.scan(content.root);
    STAR_CHECK(!orphan.has_value());
    STAR_CHECK(orphan.error().code == AssetDatabaseErrorCode::MissingSource);
    STAR_CHECK(database.findMeta("hero.glb") == indexed);

    content.write("duplicate.glb", "asset");
    const auto duplicate = database.scan(content.root);
    STAR_CHECK(!duplicate.has_value());
    STAR_CHECK(duplicate.error().code == AssetDatabaseErrorCode::DuplicateGuid);
    STAR_CHECK(database.findMeta("hero.glb") == indexed);
    STAR_CHECK(database.findMeta("duplicate.glb") == nullptr);

    content.write("duplicate.glb.meta", "");
    const auto invalid = database.scan(content.root);
    STAR_CHECK(!invalid.has_value());
    STAR_CHECK(invalid.error().code == AssetDatabaseErrorCode::InvalidMeta);
    STAR_CHECK(database.findMeta("hero.glb") == indexed);
}

STAR_TEST(cook_plan_traverses_roots_and_sub_assets_once) {
    using star::Guid;
    ContentDirectory content;
    const auto scene = Guid::generate();
    const auto animation = Guid::generate();
    const auto audio = Guid::generate();
    const auto texture = Guid::generate();
    const auto optional = Guid::generate();
    const auto model = *readAssetMeta(meta_yaml);
    const auto mesh = model.sub_assets.front().guid;
    content.writeAsset("start.scene", {scene, "star::SceneImporter", 1, {}, {}, {}});
    content.writeAsset("idle.san", {animation, "star::AnimationImporter", 1, {}, {}, {}});
    content.writeAsset("menu.audio", {audio, "star::AudioImporter", 1, {}, {}, {}});
    content.writeAsset("unused.texture", {texture, "star::TextureImporter", 1, {}, {}, {}});
    content.writeAsset("hero.glb", model);

    AssetDatabase database;
    STAR_CHECK(database.scan(content.root));
    std::map<Guid, unsigned> visits;
    const std::array always_cook{audio, scene, audio};
    const CookDependencyScanner scan = [&](Guid guid, const AssetLocation &location, const AssetMeta &meta) {
        ++visits[guid];
        if (guid == scene) {
            return std::vector<CookReference>{
                {mesh, {}, {}, "/Mesh"}, {mesh, {}, {}, "/InstancedMesh"}, {optional, {}, {}, "/Music", false}};
        }
        if (guid == mesh) {
            STAR_CHECK(location.sub_asset_index == 0);
            STAR_CHECK(meta.guid == model.guid);
            return std::vector<CookReference>{{scene, {}, {}, "/PreviewScene"}, {animation, {}, {}, "/Idle"}};
        }
        return std::vector<CookReference>{};
    };
    const auto plan = planCook(database, "start.scene", always_cook, scan);
    STAR_CHECK(plan);
    STAR_CHECK(plan->reachable.size() == 4);
    STAR_CHECK(plan->reachable.at(scene).dependencies == std::vector<Guid>{mesh});
    const std::vector mesh_dependencies{std::min(scene, animation), std::max(scene, animation)};
    STAR_CHECK(plan->reachable.at(mesh).dependencies == mesh_dependencies);
    STAR_CHECK(plan->reachable.at(animation).dependencies.empty());
    STAR_CHECK(plan->reachable.at(audio).dependencies.empty());
    STAR_CHECK(visits.size() == 4);
    for (const auto &[guid, asset] : plan->reachable) {
        STAR_CHECK(visits.at(guid) == 1);
    }
    STAR_CHECK(plan->unreferenced.size() == 2);
    STAR_CHECK(plan->unreferenced.front() == std::min(model.guid, texture));
    STAR_CHECK(plan->unreferenced.back() == std::max(model.guid, texture));
}

STAR_TEST(cook_plan_propagates_required_reference_and_strict_scanner_diagnostics) {
    using star::Guid;
    ContentDirectory content;
    const auto scene = Guid::generate();
    const auto object = Guid::generate();
    const auto target = Guid::generate();
    constexpr std::string_view type = "game::ModelComponent";
    content.writeAsset("start.scene", {scene, "star::SceneImporter", 1, {}, {}, {}});
    AssetDatabase database;
    STAR_CHECK(database.scan(content.root));

    const CookDependencyScanner scan = [&](Guid, const AssetLocation &, const AssetMeta &) {
        return std::vector<CookReference>{{target, object, std::string(type), "/model"}};
    };
    const auto missing_root = planCook(database, "missing.scene", {}, scan);
    STAR_CHECK(!missing_root && missing_root.error().code == CookPlanErrorCode::MissingStartupScene);
    STAR_CHECK(missing_root.error().source == fs::path("missing.scene"));

    const auto missing_always = planCook(database, "start.scene", std::array{target}, scan);
    STAR_CHECK(!missing_always && missing_always.error().field == "/AlwaysCook/0");
    STAR_CHECK(missing_always.error().target == target);

    const auto missing_dependency = planCook(database, "start.scene", {}, scan);
    STAR_CHECK(!missing_dependency && missing_dependency.error().code == CookPlanErrorCode::MissingRequiredAsset);
    STAR_CHECK(missing_dependency.error().source == fs::path("start.scene"));
    STAR_CHECK(missing_dependency.error().asset == scene && missing_dependency.error().object == object);
    STAR_CHECK(missing_dependency.error().type == type && missing_dependency.error().field == "/model");
    STAR_CHECK(missing_dependency.error().target == target);

    const auto invalid =
        planCook(database, "start.scene", {},
                 [&](Guid, const AssetLocation &,
                     const AssetMeta &) -> std::expected<std::vector<CookReference>, CookPlanError> {
                     return std::unexpected(
                         CookPlanError{CookPlanErrorCode::InvalidRuntimeData, {}, {}, object, {}, "/futureField", {}});
                 });
    STAR_CHECK(!invalid && invalid.error().code == CookPlanErrorCode::InvalidRuntimeData);
    STAR_CHECK(invalid.error().source == fs::path("start.scene") && invalid.error().asset == scene);
    STAR_CHECK(invalid.error().object == object && invalid.error().type == "star::SceneImporter");
    STAR_CHECK(invalid.error().field == "/futureField");
}
