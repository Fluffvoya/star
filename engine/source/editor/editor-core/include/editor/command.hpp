#pragma once

#include "editor/document.hpp"
#include "editor/export.hpp"
#include "scene/components.hpp"
#include "serialization/archive.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace star::editor {

class STAR_EDITORCORE_API EditorCommand {
  public:
    virtual ~EditorCommand() = default;
    [[nodiscard]] virtual std::string_view getName() const noexcept = 0;
    [[nodiscard]] virtual bool execute(EditorDocument &document) = 0;
    [[nodiscard]] virtual bool undo(EditorDocument &document) = 0;
};

// A resolved component property: the pointer to write and its metadata.
struct PropertySlot {
    void *value = nullptr;
    const reflect::TypeInfo *type = nullptr;
    const reflect::PropertyInfo *info = nullptr;
};

// Walks a property path such as {"position", "x"} inside one component.
[[nodiscard]] STAR_EDITORCORE_API std::optional<PropertySlot>
resolveProperty(Scene &scene, const Guid &object, reflect::TypeId component, std::span<const std::string> path);

[[nodiscard]] STAR_EDITORCORE_API std::string formatPropertyText(const PropertySlot &slot);
[[nodiscard]] STAR_EDITORCORE_API bool writePropertyText(const PropertySlot &slot, std::string_view text);

class STAR_EDITORCORE_API BatchCommand final : public EditorCommand {
  public:
    BatchCommand() = default;
    BatchCommand(const BatchCommand &) = delete;
    BatchCommand &operator=(const BatchCommand &) = delete;
    void add(std::unique_ptr<EditorCommand> command);
    [[nodiscard]] std::string_view getName() const noexcept override { return "Edit Selection"; }
    bool execute(EditorDocument &document) override;
    bool undo(EditorDocument &document) override;

  private:
    std::vector<std::unique_ptr<EditorCommand>> m_commands;
};

// A missing value resets the field to its registered constructor default.
class STAR_EDITORCORE_API EditFieldCommand final : public EditorCommand {
  public:
    EditFieldCommand(Guid object, reflect::TypeId component, std::string field,
                     std::optional<serialization::ArchiveValue> value = {});
    [[nodiscard]] std::string_view getName() const noexcept override { return "Edit Field"; }
    bool execute(EditorDocument &document) override;
    bool undo(EditorDocument &document) override;

  private:
    bool apply(EditorDocument &document, bool undo);
    Guid m_object;
    reflect::TypeId m_component;
    std::string m_field;
    std::optional<serialization::ArchiveValue> m_value;
    std::optional<serialization::ArchiveValue> m_before;
};

class STAR_EDITORCORE_API ReparentCommand final : public EditorCommand {
  public:
    ReparentCommand(Guid object, Guid parent) : m_object(object), m_parent(parent) {}
    [[nodiscard]] std::string_view getName() const noexcept override { return "Change Parent"; }
    bool execute(EditorDocument &document) override;
    bool undo(EditorDocument &document) override;

  private:
    bool apply(EditorDocument &document, Guid parent, bool keep_world);
    Guid m_object;
    Guid m_parent;
    Guid m_before;
    Transform m_local;
};

class STAR_EDITORCORE_API CreateObjectCommand final : public EditorCommand {
  public:
    CreateObjectCommand(std::string name, Guid parent = {}, std::string type_name = {});
    CreateObjectCommand(std::string name, MeshRenderer mesh, math::Vec3 position);
    [[nodiscard]] std::string_view getName() const noexcept override;
    [[nodiscard]] bool execute(EditorDocument &document) override;
    [[nodiscard]] bool undo(EditorDocument &document) override;
    [[nodiscard]] const Guid &getCreatedGuid() const noexcept { return m_guid; }

  private:
    std::string m_name;
    std::string m_type_name;
    Guid m_parent;
    Guid m_guid;
    std::optional<MeshRenderer> m_mesh;
    math::Vec3 m_position;
};

class STAR_EDITORCORE_API InsertSubtreeCommand final : public EditorCommand {
  public:
    explicit InsertSubtreeCommand(Guid original) : m_original(original) {}
    InsertSubtreeCommand(std::string prefab, Guid asset) : m_prefab(std::move(prefab)), m_asset(asset) {}
    [[nodiscard]] std::string_view getName() const noexcept override { return "Insert Subtree"; }
    bool execute(EditorDocument &document) override;
    bool undo(EditorDocument &document) override;

  private:
    Guid m_original;
    std::string m_prefab;
    Guid m_asset;
    Guid m_root;
    Guid m_parent;
    std::string m_snapshot;
};

class STAR_EDITORCORE_API DeleteObjectCommand final : public EditorCommand {
  public:
    explicit DeleteObjectCommand(Guid object);
    [[nodiscard]] std::string_view getName() const noexcept override;
    [[nodiscard]] bool execute(EditorDocument &document) override;
    [[nodiscard]] bool undo(EditorDocument &document) override;

  private:
    Guid m_object;
    Guid m_parent;
    Guid m_prefab_asset;
    std::string m_snapshot;
    bool m_captured = false;
};

class STAR_EDITORCORE_API RenameObjectCommand final : public EditorCommand {
  public:
    RenameObjectCommand(Guid object, std::string name);
    [[nodiscard]] std::string_view getName() const noexcept override;
    [[nodiscard]] bool execute(EditorDocument &document) override;
    [[nodiscard]] bool undo(EditorDocument &document) override;

  private:
    Guid m_object;
    std::string m_name;
    std::string m_before;
    bool m_has_before = false;
};

class STAR_EDITORCORE_API AddComponentCommand final : public EditorCommand {
  public:
    AddComponentCommand(Guid object, reflect::TypeId component);
    [[nodiscard]] std::string_view getName() const noexcept override;
    [[nodiscard]] bool execute(EditorDocument &document) override;
    [[nodiscard]] bool undo(EditorDocument &document) override;

  private:
    Guid m_object;
    reflect::TypeId m_component;
};

class STAR_EDITORCORE_API RemoveComponentCommand final : public EditorCommand {
  public:
    RemoveComponentCommand(Guid object, reflect::TypeId component);
    [[nodiscard]] std::string_view getName() const noexcept override;
    [[nodiscard]] bool execute(EditorDocument &document) override;
    [[nodiscard]] bool undo(EditorDocument &document) override;

  private:
    Guid m_object;
    reflect::TypeId m_component;
    serialization::ArchiveDocument m_snapshot;
};

class STAR_EDITORCORE_API SetPropertyCommand final : public EditorCommand {
  public:
    SetPropertyCommand(Guid object, reflect::TypeId component, std::vector<std::string> path, std::string text);
    [[nodiscard]] std::string_view getName() const noexcept override;
    [[nodiscard]] bool execute(EditorDocument &document) override;
    [[nodiscard]] bool undo(EditorDocument &document) override;

  private:
    [[nodiscard]] bool apply(EditorDocument &document, std::string_view text);

    Guid m_object;
    reflect::TypeId m_component;
    std::vector<std::string> m_path;
    std::string m_text;
    std::string m_before;
    bool m_has_before = false;
};

class STAR_EDITORCORE_API SetTransformCommand final : public EditorCommand {
  public:
    SetTransformCommand(Guid object, Transform transform);
    [[nodiscard]] std::string_view getName() const noexcept override;
    [[nodiscard]] bool execute(EditorDocument &document) override;
    [[nodiscard]] bool undo(EditorDocument &document) override;

  private:
    Guid m_object;
    Transform m_transform;
    std::optional<Transform> m_before;
};

} // namespace star::editor
