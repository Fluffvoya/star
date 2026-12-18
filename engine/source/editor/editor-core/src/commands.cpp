#include "editor/command.hpp"

#include "core/log.hpp"
#include "scene/scene_archive.hpp"

#include <string>
#include <utility>

namespace star::editor {
namespace {

const LogCategory k_log_category("EditorCommands", LogLevel::Info);

[[nodiscard]] const reflect::PropertyInfo *findProperty(const reflect::TypeInfo &type, std::string_view name) {
    for (const reflect::PropertyInfo &property : type.properties) {
        if (property.name == name) {
            return &property;
        }
    }
    return nullptr;
}

} // namespace

std::optional<PropertySlot> resolveProperty(Scene &scene, const Guid &object, reflect::TypeId component,
                                            std::span<const std::string> path) {
    if (path.empty()) {
        return std::nullopt;
    }
    GameObject *target = scene.findObject(object);
    if (target == nullptr) {
        return std::nullopt;
    }
    void *current = scene.findComponent(target->getHandle(), component);
    const reflect::TypeInfo *current_type = scene.findComponentType(component);
    if (current == nullptr || current_type == nullptr) {
        return std::nullopt;
    }
    for (std::size_t index = 0; index < path.size(); ++index) {
        const reflect::PropertyInfo *property = findProperty(*current_type, path[index]);
        if (property == nullptr || property->get_mutable == nullptr ||
            reflect::hasFlag(property->flags, reflect::PropertyFlags::ReadOnly)) {
            return std::nullopt;
        }
        void *member = property->get_mutable(current);
        if (member == nullptr) {
            return std::nullopt;
        }
        if (index + 1 == path.size()) {
            return PropertySlot{member, property->nestedType(), property};
        }
        current_type = property->nestedType();
        if (current_type == nullptr) {
            return std::nullopt;
        }
        current = member;
    }
    return std::nullopt;
}

std::string formatPropertyText(const PropertySlot &slot) {
    if (slot.info == nullptr || slot.value == nullptr) {
        return {};
    }
    if (slot.type != nullptr && slot.type->kind == reflect::TypeKind::Enum && slot.type->enum_ops.get != nullptr) {
        const auto value = slot.type->enum_ops.get(slot.value);
        for (const auto &entry : slot.type->enum_entries) {
            if (entry.value == value) {
                return std::string(entry.name);
            }
        }
    }
    return slot.info->format_scalar != nullptr ? slot.info->format_scalar(slot.value) : std::string{};
}

bool writePropertyText(const PropertySlot &slot, std::string_view text) {
    if (slot.info == nullptr || slot.value == nullptr) {
        return false;
    }
    if (slot.type != nullptr && slot.type->kind == reflect::TypeKind::Enum && slot.type->enum_ops.set != nullptr) {
        for (const auto &entry : slot.type->enum_entries) {
            if (entry.name == text) {
                slot.type->enum_ops.set(slot.value, entry.value);
                return true;
            }
        }
        return false;
    }
    return slot.info->parse_scalar != nullptr && slot.info->parse_scalar(text, slot.value);
}

CreateObjectCommand::CreateObjectCommand(std::string name, Guid parent, std::string type_name)
    : m_name(std::move(name)), m_type_name(std::move(type_name)), m_parent(parent), m_guid(Guid::generate()) {}

CreateObjectCommand::CreateObjectCommand(std::string name, MeshRenderer mesh, math::Vec3 position)
    : m_name(std::move(name)), m_guid(Guid::generate()), m_mesh(std::move(mesh)), m_position(position) {}

std::string_view CreateObjectCommand::getName() const noexcept { return m_mesh ? "Place Model" : "Create Object"; }

bool CreateObjectCommand::execute(EditorDocument &document) {
    Scene &scene = document.getScene();
    auto created = scene.createObject(m_name, m_guid, m_type_name);
    if (!created) {
        return false;
    }
    if (m_mesh) {
        if (!scene.queueAddComponent(*created, componentTypeId<MeshRenderer>(), &*m_mesh)) {
            static_cast<void>(scene.queueDestroy(*created));
            static_cast<void>(scene.commitCommands());
            return false;
        }
        Transform transform;
        transform.position = m_position;
        scene.findObject(*created)->setTransform(transform);
    }
    if (m_parent.isValid()) {
        if (GameObject *parent = scene.findObject(m_parent); parent != nullptr) {
            static_cast<void>(scene.queueSetParent(*created, parent->getHandle(), true));
        }
    }
    if (!scene.commitCommands()) {
        static_cast<void>(scene.queueDestroy(*created));
        static_cast<void>(scene.commitCommands());
        return false;
    }
    document.select(m_guid, false);
    document.markDirty();
    return true;
}

bool CreateObjectCommand::undo(EditorDocument &document) {
    Scene &scene = document.getScene();
    const auto *object = scene.findObject(m_guid);
    if (!object || !scene.queueDestroy(object->getHandle()) || !scene.commitCommands()) {
        return false;
    }
    document.clearSelection();
    document.markDirty();
    return true;
}

DeleteObjectCommand::DeleteObjectCommand(Guid object) : m_object(object) {}

std::string_view DeleteObjectCommand::getName() const noexcept { return "Delete Object"; }

bool DeleteObjectCommand::execute(EditorDocument &document) {
    Scene &scene = document.getScene();
    GameObject *object = scene.findObject(m_object);
    if (object == nullptr) {
        return false;
    }
    const auto *parent = object->getParent();
    m_parent = parent ? parent->getGuid() : Guid{};
    auto snapshot = savePrefabYaml(scene, object->getHandle());
    if (!snapshot) {
        log::warning(k_log_category, "Cannot snapshot the object before deleting it");
        return false;
    }
    m_snapshot = std::move(*snapshot);
    m_captured = true;
    m_prefab_asset = Guid::generate();
    static_cast<void>(scene.queueDestroy(object->getHandle()));
    static_cast<void>(scene.commitCommands());
    document.clearSelection();
    document.markDirty();
    return true;
}

bool DeleteObjectCommand::undo(EditorDocument &document) {
    if (!m_captured) {
        return false;
    }
    Scene &scene = document.getScene();
    auto restored =
        instantiatePrefabYaml(scene, m_snapshot, m_prefab_asset, {}, serialization::LoadPolicy::Preserve, true);
    if (!restored) {
        log::warning(k_log_category, "Cannot restore the deleted object");
        return false;
    }
    if (m_parent.isValid()) {
        if (GameObject *parent = scene.findObject(m_parent); parent != nullptr) {
            static_cast<void>(scene.queueSetParent(restored->root, parent->getHandle(), false));
        }
    }
    static_cast<void>(scene.commitCommands());
    if (GameObject *object = scene.findObject(restored->root); object != nullptr) {
        document.select(object->getGuid(), false);
    }
    document.markDirty();
    return true;
}

RenameObjectCommand::RenameObjectCommand(Guid object, std::string name) : m_object(object), m_name(std::move(name)) {}

std::string_view RenameObjectCommand::getName() const noexcept { return "Rename Object"; }

bool RenameObjectCommand::execute(EditorDocument &document) {
    GameObject *object = document.getScene().findObject(m_object);
    if (object == nullptr) {
        return false;
    }
    if (!m_has_before) {
        m_before = object->getName();
        m_has_before = true;
    }
    object->setName(m_name);
    document.markDirty();
    return true;
}

bool RenameObjectCommand::undo(EditorDocument &document) {
    auto *object = document.getScene().findObject(m_object);
    if (!object || !m_has_before) {
        return false;
    }
    object->setName(m_before);
    document.markDirty();
    return true;
}

AddComponentCommand::AddComponentCommand(Guid object, reflect::TypeId component)
    : m_object(object), m_component(component) {}

std::string_view AddComponentCommand::getName() const noexcept { return "Add Component"; }

bool AddComponentCommand::execute(EditorDocument &document) {
    Scene &scene = document.getScene();
    const auto *object = scene.findObject(m_object);
    if (object == nullptr) {
        return false;
    }
    const auto handle = object->getHandle();
    if (std::as_const(scene).findComponent(handle, m_component) != nullptr ||
        !scene.queueAddComponent(handle, m_component) || !scene.commitCommands()) {
        return false;
    }
    document.markDirty();
    return true;
}

bool AddComponentCommand::undo(EditorDocument &document) {
    Scene &scene = document.getScene();
    const auto *object = scene.findObject(m_object);
    if (object == nullptr) {
        return false;
    }
    const auto handle = object->getHandle();
    if (std::as_const(scene).findComponent(handle, m_component) == nullptr ||
        !scene.queueRemoveComponent(handle, m_component) || !scene.commitCommands()) {
        return false;
    }
    document.markDirty();
    return true;
}

RemoveComponentCommand::RemoveComponentCommand(Guid object, reflect::TypeId component)
    : m_object(object), m_component(component) {}

std::string_view RemoveComponentCommand::getName() const noexcept { return "Remove Component"; }

bool RemoveComponentCommand::execute(EditorDocument &document) {
    Scene &scene = document.getScene();
    const auto *object = scene.findObject(m_object);
    const auto *type = scene.findComponentType(m_component);
    if (!object || !type || m_component == componentTypeId<Transform>()) {
        return false;
    }
    const auto handle = object->getHandle();
    const auto *value = std::as_const(scene).findComponent(handle, m_component);
    if (!value) {
        return false;
    }
    // History survives module reloads, so keep only serialized data.
    auto snapshot = serialization::captureObject(*type, value);
    if (!snapshot || !scene.queueRemoveComponent(handle, m_component) || !scene.commitCommands()) {
        return false;
    }
    m_snapshot = std::move(*snapshot);
    document.markDirty();
    return true;
}

bool RemoveComponentCommand::undo(EditorDocument &document) {
    Scene &scene = document.getScene();
    const auto *object = scene.findObject(m_object);
    if (!object) {
        return false;
    }
    const auto handle = object->getHandle();
    if (std::as_const(scene).findComponent(handle, m_component) || !scene.queueRestoreComponent(handle, m_snapshot) ||
        !scene.commitCommands()) {
        return false;
    }
    document.markDirty();
    return true;
}

SetPropertyCommand::SetPropertyCommand(Guid object, reflect::TypeId component, std::vector<std::string> path,
                                       std::string text)
    : m_object(object), m_component(component), m_path(std::move(path)), m_text(std::move(text)) {}

std::string_view SetPropertyCommand::getName() const noexcept { return "Edit Property"; }

bool SetPropertyCommand::apply(EditorDocument &document, std::string_view text) {
    const auto slot = resolveProperty(document.getScene(), m_object, m_component, m_path);
    if (!slot) {
        return false;
    }
    return writePropertyText(*slot, text);
}

bool SetPropertyCommand::execute(EditorDocument &document) {
    if (!m_has_before) {
        const auto slot = resolveProperty(document.getScene(), m_object, m_component, m_path);
        if (!slot) {
            return false;
        }
        m_before = formatPropertyText(*slot);
        if (slot->type != nullptr && slot->type->kind == reflect::TypeKind::Enum && m_before.empty()) {
            return false;
        }
        m_has_before = true;
    }
    if (!apply(document, m_text)) {
        return false;
    }
    document.markDirty();
    return true;
}

bool SetPropertyCommand::undo(EditorDocument &document) {
    if (!m_has_before || !apply(document, m_before)) {
        return false;
    }
    document.markDirty();
    return true;
}

SetTransformCommand::SetTransformCommand(Guid object, Transform transform) : m_object(object), m_transform(transform) {}

std::string_view SetTransformCommand::getName() const noexcept { return "Edit Transform"; }

bool SetTransformCommand::execute(EditorDocument &document) {
    auto *object = document.getScene().findObject(m_object);
    if (!object) {
        return false;
    }
    if (!m_before) {
        m_before = object->getTransform();
    }
    object->setTransform(m_transform);
    document.markDirty();
    return true;
}

bool SetTransformCommand::undo(EditorDocument &document) {
    auto *object = document.getScene().findObject(m_object);
    if (!object || !m_before) {
        return false;
    }
    object->setTransform(*m_before);
    document.markDirty();
    return true;
}

} // namespace star::editor
