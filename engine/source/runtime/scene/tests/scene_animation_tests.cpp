#include "asset-pipeline/skeletal_cook.hpp"
#include "scene/scene.hpp"
#include "scene/static_render_snapshot.hpp"
#include "scene/world.hpp"
#include "test_support.hpp"

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace {
using namespace star;

struct TemporaryFiles {
    std::filesystem::path directory = std::filesystem::temp_directory_path() / Guid::generate().toString();
    TemporaryFiles() { std::filesystem::create_directory(directory); }
    ~TemporaryFiles() {
        std::error_code error;
        for (const auto *name :
             {"rig.ssk", "idle.san", "move.san", "gesture.san", "runner.animgraph", "triangle.ssm"}) {
            std::filesystem::remove(directory / name, error);
        }
        std::filesystem::remove(directory, error);
    }

    std::filesystem::path write(std::string_view name, std::span<const std::byte> bytes) const {
        const auto path = directory / name;
        std::ofstream stream(path, std::ios::binary);
        stream.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        STAR_CHECK(stream.good());
        return path;
    }
};

bool near(float value, float expected) { return std::abs(value - expected) < 0.025F; }

STAR_TEST(sceneAnimationLoadsGraphsAndPublishesPosesEventsAndRootMotionBeforeRendering) {
    const TemporaryFiles files;
    AssetManager assets;
    const auto rig_id = Guid::generate();
    const auto graph_id = Guid::generate();
    const auto pose_id = Guid::generate();
    const auto idle_id = Guid::generate();
    const auto gesture_id = Guid::generate();
    const auto mesh_id = Guid::generate();

    const std::array joints{SourceJoint{"root", -1, {}}, SourceJoint{"joint", 0, {}}};
    SourceAnimation movement{"move", 2.0F, std::vector<SourceJointTrack>(joints.size())};
    movement.tracks[0].translations = {{0.0F, {}}, {2.0F, {4.0F, 0.0F, 0.0F}}};
    movement.tracks[1].translations = {{0.0F, {}}, {2.0F, {2.0F, 0.0F, 0.0F}}};
    SourceAnimation gesture{"gesture", 1.0F, std::vector<SourceJointTrack>(joints.size()), true};
    gesture.tracks[1].translations = {{0.0F, {}}, {1.0F, {0.0F, 2.0F, 0.0F}}};
    const std::array clips{SourceAnimation{"idle", 2.0F, std::vector<SourceJointTrack>(joints.size())}, movement,
                           gesture};
    const auto cooked = cookSkeletalAnimation(joints, clips);
    STAR_CHECK(cooked);
    STAR_CHECK(assets.registerBlob(rig_id, files.write("rig.ssk", cooked->skeleton)));
    STAR_CHECK(assets.registerBlob(idle_id, files.write("idle.san", cooked->clips[0])));
    STAR_CHECK(assets.registerBlob(pose_id, files.write("move.san", cooked->clips[1])));
    STAR_CHECK(assets.registerBlob(gesture_id, files.write("gesture.san", cooked->clips[2])));
    const auto graph =
        "Type: AnimationGraph\nVersion: 1\nProperties:\n"
        "  Initial: 0\n  RootMotionJoint: 0\n"
        "  Parameters: [{Type: Bool, Default: false}, {Type: Float, Default: 0}, {Type: Int, Default: 1}]\n"
        "  States:\n    - {Name: Idle, Clip: " +
        idle_id.toString() + "}\n    - Name: Walk\n      Clip: " + pose_id.toString() +
        "\n      Events: [{Time: 0.5, Name: Footstep}]\n"
        "      BlendSpace:\n        XParameter: 1\n        X: [0, 1]\n"
        "        YParameter: 2\n        Y: [0, 2]\n"
        "        Clips: [" +
        idle_id.toString() + ", " + pose_id.toString() + ", " + idle_id.toString() + ", " + idle_id.toString() +
        "]\n"
        "      Layers: [{Clip: " +
        gesture_id.toString() +
        ", Weight: 1, Parameter: 1, Mask: [0, 1]}]\n"
        "  Transitions:\n    - From: 0\n      To: 1\n      Duration: 0\n"
        "      Conditions: [{Parameter: 0, Comparison: Equal, Value: true}]\n";
    STAR_CHECK(assets.registerBlob(graph_id, files.write("runner.animgraph", std::as_bytes(std::span(graph)))));

    SkinnedModelAsset mesh;
    auto &part = mesh.geometry.parts.emplace_back();
    part.vertices = {{{0, 0, 0}, {0, 0, 1}, {}}, {{1, 0, 0}, {0, 0, 1}, {}}, {{0, 1, 0}, {0, 0, 1}, {}}};
    part.indices = {0, 1, 2};
    mesh.palette.push_back({cooked->joint_remap[1], math::Mat4::identity()});
    mesh.influences.emplace_back(3, SkinWeights{{}, {255, 0, 0, 0}});
    const auto bytes = writeSkinnedModel(mesh);
    STAR_CHECK(bytes && assets.registerAsset<SkinnedModelAsset>(mesh_id, files.write("triangle.ssm", *bytes)));

    World world;
    world.setAssetManager(&assets);
    const auto created = world.createScene();
    STAR_CHECK(created);
    auto &scene = **created;
    const auto moving = scene.createObject("Moving");
    const auto idle = scene.createObject("Idle");
    STAR_CHECK(moving && idle);
    Animator animator;
    animator.graph = graph_id;
    animator.skeleton = rig_id;
    STAR_CHECK(scene.queueAddComponent(*moving, componentTypeId<Animator>(), &animator));
    STAR_CHECK(scene.queueAddComponent(*idle, componentTypeId<Animator>(), &animator));
    const SkeletalMeshRenderer renderer{mesh_id, true, 1};
    STAR_CHECK(scene.queueAddComponent(*moving, componentTypeId<SkeletalMeshRenderer>(), &renderer));
    STAR_CHECK(scene.commitCommands() && world.beginPlay());
    auto *active = scene.findComponent<Animator>(*moving);
    const auto *inactive = scene.findComponent<const Animator>(*idle);
    STAR_CHECK(active && inactive && active->setBool(0, true) && active->setFloat(1, 0.5F));
    STAR_CHECK(world.tick(0.5F) && active->status() == AnimatorStatus::Ready &&
               inactive->status() == AnimatorStatus::Ready);
    STAR_CHECK(active->events().size() == 1 && active->events().front() == "Footstep");
    STAR_CHECK(near(active->rootMotion().x, 0.25F) && near(inactive->rootMotion().x, 0.0F));
    STAR_CHECK(near(active->pose()[0].columns[3].x, 0.0F) && near(active->pose()[1].columns[3].x, 0.125F));
    STAR_CHECK(near(active->pose()[0].columns[3].y, 0.0F) && near(active->pose()[1].columns[3].y, 0.25F));
    STAR_CHECK(inactive->events().empty() && near(inactive->pose()[1].columns[3].x, 0.0F));

    const auto snapshot = extractStaticRenderSnapshot(scene, assets, 1);
    STAR_CHECK(snapshot && snapshot->model.parts.size() == 1);
    STAR_CHECK(near(snapshot->model.parts.front().vertices.front().position.x, 0.125F));
    STAR_CHECK(world.tick(0.25F) && active->events().empty() && near(active->rootMotion().x, 0.125F));

    active->graph = Guid::generate();
    STAR_CHECK(world.tick(0.1F) && active->status() == AnimatorStatus::MissingAsset && active->pose().empty());
}

} // namespace
