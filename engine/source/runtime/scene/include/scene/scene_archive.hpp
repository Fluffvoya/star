#pragma once

#include "scene/scene.hpp"
#include "serialization/archive.hpp"

#include <optional>

namespace star {

struct LoadedScene {
    Scene *scene;
    std::vector<serialization::ArchiveError> diagnostics;
};

struct PrefabOverride {
    Guid object;
    std::string_view path;
    serialization::ArchiveValue value;
};

struct PrefabInstance {
    ObjectHandle root;
    std::vector<serialization::ArchiveError> diagnostics;
};

enum class SceneSnapshotRestore : std::uint8_t { Play, Reload, Cook };

[[nodiscard]] STAR_SCENE_API std::expected<std::string, serialization::ArchiveError> saveSceneYaml(const Scene &scene);
[[nodiscard]] STAR_SCENE_API std::expected<LoadedScene, serialization::ArchiveError>
loadSceneYaml(World &world, std::string_view source,
              serialization::LoadPolicy policy = serialization::LoadPolicy::Preserve,
              std::span<const reflect::TypeInfo *const> component_types = {},
              SceneSnapshotRestore mode = SceneSnapshotRestore::Play);

[[nodiscard]] STAR_SCENE_API std::expected<std::vector<std::byte>, serialization::ArchiveError>
saveSceneBinary(const Scene &scene);
[[nodiscard]] STAR_SCENE_API std::expected<LoadedScene, serialization::ArchiveError>
loadSceneBinary(World &world, std::span<const std::byte> source,
                serialization::LoadPolicy policy = serialization::LoadPolicy::Preserve,
                SceneSnapshotRestore mode = SceneSnapshotRestore::Play);

[[nodiscard]] STAR_SCENE_API std::expected<std::string, serialization::ArchiveError> savePrefabYaml(const Scene &scene,
                                                                                                    ObjectHandle root);

// Editor history can retain instance links even when the subtree root is itself an instance.
[[nodiscard]] STAR_SCENE_API std::expected<std::string, serialization::ArchiveError>
snapshotSubtree(const Scene &scene, ObjectHandle root, bool duplicate = false);

struct PrefabLink {
    Guid asset;
    Guid source;
};
[[nodiscard]] STAR_SCENE_API std::optional<PrefabLink> prefabLink(Scene &scene, ObjectHandle root);
[[nodiscard]] STAR_SCENE_API bool recordPrefabOverride(Scene &scene, ObjectHandle root, std::string_view path,
                                                       const serialization::ArchiveValue *value);
[[nodiscard]] STAR_SCENE_API std::expected<std::string, serialization::ArchiveError>
applyPrefabOverrides(std::string_view source, std::span<const PrefabOverride> overrides);

// With preserve_guids the snapshot keeps its object identities and is not marked as a prefab instance.
[[nodiscard]] STAR_SCENE_API std::expected<PrefabInstance, serialization::ArchiveError> instantiatePrefabYaml(
    Scene &scene, std::string_view source, Guid prefab_asset, std::span<const PrefabOverride> overrides = {},
    serialization::LoadPolicy policy = serialization::LoadPolicy::Preserve, bool preserve_guids = false,
    SceneSnapshotRestore mode = SceneSnapshotRestore::Play);

[[nodiscard]] STAR_SCENE_API std::expected<PrefabInstance, serialization::ArchiveError>
instantiatePrefabBinary(Scene &scene, std::span<const std::byte> source, Guid prefab_asset,
                        std::span<const PrefabOverride> overrides = {}, bool preserve_guids = false);

} // namespace star
