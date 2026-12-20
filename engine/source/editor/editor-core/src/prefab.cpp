#include "editor/prefab.hpp"

#include "asset-pipeline/asset_database.hpp"
#include "editor/file_io.hpp"
#include "scene/world.hpp"

#include <fstream>

namespace star::editor {
namespace {
using namespace serialization;
namespace fs = std::filesystem;

std::string readSource(const fs::path &path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

std::string fieldPath(std::string_view type, std::string_view name) {
    return "Components/" + std::string(type) + "/" + std::string(name);
}

auto failure(const fs::path &path) {
    return std::unexpected(EditorError{EditorErrorCode::InvalidProject, "Invalid prefab: " + path.string()});
}
} // namespace

std::expected<Guid, EditorError> createPrefabAsset(const Scene &scene, ObjectHandle root, const fs::path &path) {
    const auto yaml = savePrefabYaml(scene, root);
    auto sidecar = path;
    sidecar += ".meta";
    const auto id = Guid::generate();
    const auto meta = asset_pipeline::writeAssetMeta({id, "Prefab", 1, {}, {}, {}});
    std::error_code error;
    if (!yaml || !meta || path.extension() != ".prefab" || fs::exists(path, error) || error ||
        fs::exists(sidecar, error) || error) {
        return failure(path);
    }
    if (auto saved = writeEditorFile(path, *yaml); !saved) {
        return std::unexpected(saved.error());
    }
    if (auto saved = writeEditorFile(sidecar, *meta); !saved) {
        fs::remove(path, error);
        return std::unexpected(saved.error());
    }
    return id;
}

std::expected<PrefabSource, EditorError> inspectPrefab(World &world, const fs::path &path) {
    auto sidecar = path;
    sidecar += ".meta";
    const auto meta = asset_pipeline::readAssetMeta(readSource(sidecar));
    if (!meta || meta->importer != "Prefab" || world.isPlaying()) {
        return failure(path);
    }
    PrefabSource result;
    result.path = path;
    result.text = readSource(path);
    const auto created = world.createScene();
    if (!created) {
        return failure(path);
    }
    auto &scene = **created;
    struct Cleanup {
        Scene &scene;
        ~Cleanup() { scene.getWorld().unloadScene(scene); }
    } cleanup{scene};
    const auto instance = instantiatePrefabYaml(scene, result.text, meta->guid, {}, LoadPolicy::Preserve, true,
                                                SceneSnapshotRestore::Cook);
    if (!instance || prefabLink(scene, instance->root)) {
        return failure(path);
    }
    const auto *object = scene.findObject(instance->root);
    result.link = {meta->guid, object->getGuid()};
    result.name = object->getName();
    for (const auto id : scene.getComponentTypes(instance->root)) {
        const auto *type = scene.findComponentType(id);
        auto snapshot = captureObject(*type, scene.findComponent(instance->root, id));
        if (snapshot) {
            result.components.emplace(id, std::move(*snapshot));
        }
    }
    return result;
}

ApplyPrefabFieldCommand::ApplyPrefabFieldCommand(PrefabSource source, reflect::TypeId component, std::string field,
                                                 ArchiveValue value)
    : m_source(std::move(source)), m_component(component), m_field(std::move(field)), m_value(std::move(value)) {}

bool ApplyPrefabFieldCommand::execute(EditorDocument &document) {
    auto &scene = document.getScene();
    if (scene.getWorld().isPlaying() || readSource(m_source.path) != m_source.text ||
        !m_source.components.contains(m_component)) {
        return false;
    }
    if (m_updated.empty()) {
        const auto &base = m_source.components.at(m_component);
        if (!base.fields.contains(m_field)) {
            return false;
        }
        const auto path = fieldPath(base.type_name, m_field);
        const PrefabOverride change{m_source.link.source, path, m_value};
        auto updated = applyPrefabOverrides(m_source.text, std::span(&change, 1));
        if (!updated) {
            return false;
        }
        m_updated = std::move(*updated);
        for (const auto handle : scene.getObjects()) {
            const auto link = prefabLink(scene, handle);
            if (!link || link->asset != m_source.link.asset || link->source != m_source.link.source) {
                continue;
            }
            const auto *type = scene.findComponentType(m_component);
            if (!type) {
                return false;
            }
            const auto current = captureObject(*type, scene.findComponent(handle, m_component));
            if (current && current->fields.contains(m_field) &&
                current->fields.at(m_field) == base.fields.at(m_field)) {
                m_changes.add(std::make_unique<EditFieldCommand>(scene.findObject(handle)->getGuid(), m_component,
                                                                 m_field, m_value));
                m_has_changes = true;
            }
        }
    }
    if (m_has_changes && !m_changes.execute(document)) {
        return false;
    }
    if (!writeEditorFile(m_source.path, m_updated)) {
        if (m_has_changes) {
            m_changes.undo(document);
        }
        return false;
    }
    document.markDirty();
    return true;
}

bool ApplyPrefabFieldCommand::undo(EditorDocument &document) {
    if (readSource(m_source.path) != m_updated || (m_has_changes && !m_changes.undo(document))) {
        return false;
    }
    if (!writeEditorFile(m_source.path, m_source.text)) {
        if (m_has_changes) {
            m_changes.execute(document);
        }
        return false;
    }
    document.markDirty();
    return true;
}

void syncPrefabOverrides(Scene &scene, const fs::path &scene_path) {
    auto content = scene_path.parent_path();
    while (!content.empty() && content != content.root_path() && content.filename() != "Content") {
        content = content.parent_path();
    }
    if (content.filename() != "Content" || scene.getWorld().isPlaying()) {
        return;
    }
    asset_pipeline::AssetDatabase database;
    std::map<Guid, PrefabSource> sources;
    bool scanned = false;
    for (const auto handle : scene.getObjects()) {
        const auto link = prefabLink(scene, handle);
        if (!link) {
            continue;
        }
        if (!scanned) {
            if (!database.scan(content)) {
                return;
            }
            scanned = true;
        }
        if (!sources.contains(link->asset)) {
            const auto *location = database.findAsset(link->asset);
            if (!location) {
                continue;
            }
            auto source = inspectPrefab(scene.getWorld(), content / location->source);
            if (!source) {
                continue;
            }
            sources.emplace(link->asset, std::move(*source));
        }
        const auto &base = sources.at(link->asset);
        if (base.link.source != link->source) {
            continue;
        }
        const ArchiveValue name{scene.findObject(handle)->getName()};
        static_cast<void>(
            recordPrefabOverride(scene, handle, "Name", name == ArchiveValue{base.name} ? nullptr : &name));
        for (const auto &[id, component] : base.components) {
            const auto *type = scene.findComponentType(id);
            if (!type) {
                continue;
            }
            const auto current = captureObject(*type, scene.findComponent(handle, id));
            if (!current) {
                continue;
            }
            for (const auto &[key, value] : component.fields) {
                if (const auto found = current->fields.find(key); found != current->fields.end()) {
                    static_cast<void>(recordPrefabOverride(scene, handle, fieldPath(component.type_name, key),
                                                           value == found->second ? nullptr : &found->second));
                }
            }
        }
    }
}

} // namespace star::editor
