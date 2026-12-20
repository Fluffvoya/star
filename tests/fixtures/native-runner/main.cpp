#include "components/steps.hpp"
#include "scene/scene_archive.hpp"
#include "scene/world.hpp"

#include <fstream>
#include <iostream>

namespace {
using namespace star;
using namespace star::serialization;

bool writeFile(const std::filesystem::path &path, std::string_view text) {
    std::ofstream output(path, std::ios::binary);
    output << text;
    output.close();
    return output.good();
}

std::string readFile(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        return 2;
    }
    const std::filesystem::path project(argv[1]);
    const auto module = project / "Build/native/star-project-module.dll";
    const auto content = project / "Content";
    const auto source = content / "start.scene";
    const auto prefab = content / "ball.prefab";
    const auto sidecar = content / "ball.prefab.meta";
    if (std::filesystem::exists(prefab) || std::filesystem::exists(sidecar)) {
        return 3;
    }
    World world;
    if (!world.loadGameModule(module)) {
        return 4;
    }
    auto loaded = loadSceneYaml(world, readFile(source), LoadPolicy::Strict);
    if (!loaded) {
        return 5;
    }
    auto &scene = *loaded->scene;
    Guid ball;
    for (const auto handle : scene.getObjects()) {
        const auto *object = scene.findObject(handle);
        if (object->getName() == "Ball") {
            ball = object->getGuid();
        }
    }
    if (!ball.isValid()) {
        return 6;
    }
    const auto original = savePrefabYaml(scene, scene.findObject(ball)->getHandle());
    const PrefabOverride count{ball, "Components/game::Steps/count", ArchiveValue{PlainScalar{"10"}}};
    const auto asset = Guid::generate();
    if (!original) {
        return 7;
    }
    const auto edited = applyPrefabOverrides(*original, std::span(&count, 1));
    if (!edited || !writeFile(prefab, *edited) ||
        !writeFile(sidecar, "StarFile: Meta\nGuid: " + asset.toString() + "\nImporter: Prefab\nImporterVersion: 1\n")) {
        return 8;
    }
    const PrefabOverride rename{ball, "Name", ArchiveValue{std::string("Second")}};
    const auto instance =
        instantiatePrefabYaml(scene, readFile(prefab), asset, std::span(&rename, 1), LoadPolicy::Strict);
    if (!instance) {
        return 9;
    }
    const auto second = scene.findObject(instance->root)->getGuid();
    const auto saved = saveSceneYaml(scene);
    if (!saved || !writeFile(source, *saved) || !world.unloadScene(scene)) {
        return 10;
    }
    auto reopened = loadSceneYaml(world, readFile(source), LoadPolicy::Strict);
    if (!reopened || !world.beginPlay() || !world.tick(1.F / 60.F)) {
        return 11;
    }
    const auto steps = [&](Guid id) {
        auto *object = reopened->scene->findObject(id);
        auto *value = object ? object->tryGetComponent<game::Steps>() : nullptr;
        return value ? value->count : -1;
    };
    std::cout << "Runner steps " << steps(ball) << ", " << steps(second) << '\n';
    return steps(ball) == 7 && steps(second) == 12 && world.endPlay() ? 0 : 12;
}
