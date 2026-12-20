#pragma once

#include "editor/command.hpp"
#include "scene/scene_archive.hpp"

namespace star::editor {

struct PrefabSource {
    std::filesystem::path path;
    std::string text;
    PrefabLink link;
    std::string name;
    std::map<reflect::TypeId, serialization::ArchiveDocument> components;
};

[[nodiscard]] STAR_EDITORCORE_API std::expected<Guid, EditorError>
createPrefabAsset(const Scene &scene, ObjectHandle root, const std::filesystem::path &path);
[[nodiscard]] STAR_EDITORCORE_API std::expected<PrefabSource, EditorError>
inspectPrefab(World &world, const std::filesystem::path &path);

class STAR_EDITORCORE_API ApplyPrefabFieldCommand final : public EditorCommand {
  public:
    ApplyPrefabFieldCommand(PrefabSource source, reflect::TypeId component, std::string field,
                            serialization::ArchiveValue value);
    [[nodiscard]] std::string_view getName() const noexcept override { return "Apply to Prefab"; }
    bool execute(EditorDocument &document) override;
    bool undo(EditorDocument &document) override;

  private:
    PrefabSource m_source;
    reflect::TypeId m_component;
    std::string m_field;
    serialization::ArchiveValue m_value;
    std::string m_updated;
    BatchCommand m_changes;
    bool m_has_changes = false;
};

// Called before saving an authored scene. Missing assets retain their last known overrides.
STAR_EDITORCORE_API void syncPrefabOverrides(Scene &scene, const std::filesystem::path &scene_path);

} // namespace star::editor
