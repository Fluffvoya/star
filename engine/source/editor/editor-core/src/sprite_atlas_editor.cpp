#include "editor/sprite_atlas_editor.hpp"

#include "serialization/archive.hpp"

#include <utility>

namespace star::editor {
namespace {

std::unexpected<AtlasEditError> error(AtlasEditErrorCode code, std::string detail) {
    return std::unexpected(AtlasEditError{code, std::move(detail)});
}

} // namespace

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::open(std::string_view yaml) {
    const auto document = serialization::readYaml(yaml);
    if (!document) {
        return error(AtlasEditErrorCode::ParseFailed, "Cannot parse sprite atlas YAML");
    }
    const auto atlas = readSpriteAtlas(*document);
    if (!atlas) {
        return error(AtlasEditErrorCode::ParseFailed, atlas.error().path);
    }
    m_atlas = *atlas;
    m_dirty = false;
    return {};
}

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::setAtlas(SpriteAtlasAsset atlas) {
    return commit(std::move(atlas), AtlasEditErrorCode::InvalidRect);
}

std::expected<std::string, AtlasEditError> SpriteAtlasEditorModel::toYaml() const {
    const auto document = writeSpriteAtlas(m_atlas);
    if (!document) {
        return error(AtlasEditErrorCode::ParseFailed, document.error().path);
    }
    auto yaml = serialization::writeYaml(*document);
    if (!yaml) {
        return error(AtlasEditErrorCode::ParseFailed, yaml.error().path);
    }
    return *yaml;
}

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::commit(SpriteAtlasAsset next, AtlasEditErrorCode code) {
    // Writing validates every page and region, so a rejected edit never reaches the panel.
    if (!writeSpriteAtlas(next)) {
        return error(code, "Rejected by sprite atlas validation");
    }
    m_atlas = std::move(next);
    m_dirty = true;
    return {};
}

SpriteRegion *SpriteAtlasEditorModel::find(std::string_view name) noexcept {
    for (auto &region : m_atlas.regions) {
        if (region.name == name) {
            return &region;
        }
    }
    return nullptr;
}

std::expected<void, AtlasEditError>
SpriteAtlasEditorModel::addRegion(std::string name, std::array<std::uint32_t, 4> rect, std::uint32_t page) {
    if (name.empty()) {
        return error(AtlasEditErrorCode::DuplicateName, "Region name is empty");
    }
    if (findSpriteRegion(m_atlas, name) != nullptr) {
        return error(AtlasEditErrorCode::DuplicateName, std::move(name));
    }
    if (m_atlas.regions.size() >= SpriteAtlasAsset::max_regions) {
        return error(AtlasEditErrorCode::InvalidRect, "Region table is full");
    }
    auto next = m_atlas;
    SpriteRegion region;
    region.name = std::move(name);
    region.rect = rect;
    region.page = page;
    next.regions.push_back(std::move(region));
    return commit(std::move(next), AtlasEditErrorCode::InvalidRect);
}

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::removeRegion(std::string_view name) {
    if (find(name) == nullptr) {
        return error(AtlasEditErrorCode::UnknownRegion, std::string(name));
    }
    auto next = m_atlas;
    std::erase_if(next.regions, [name](const SpriteRegion &region) { return region.name == name; });
    return commit(std::move(next), AtlasEditErrorCode::UnknownRegion);
}

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::renameRegion(std::string_view name, std::string next_name) {
    auto *region = find(name);
    if (region == nullptr) {
        return error(AtlasEditErrorCode::UnknownRegion, std::string(name));
    }
    if (next_name.empty() || (next_name != name && findSpriteRegion(m_atlas, next_name) != nullptr)) {
        return error(AtlasEditErrorCode::DuplicateName, std::move(next_name));
    }
    auto next = m_atlas;
    for (auto &entry : next.regions) {
        if (entry.name == name) {
            entry.name = std::move(next_name);
        }
    }
    return commit(std::move(next), AtlasEditErrorCode::DuplicateName);
}

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::setRect(std::string_view name,
                                                                    std::array<std::uint32_t, 4> rect) {
    if (find(name) == nullptr) {
        return error(AtlasEditErrorCode::UnknownRegion, std::string(name));
    }
    auto next = m_atlas;
    for (auto &entry : next.regions) {
        if (entry.name == name) {
            entry.rect = rect;
        }
    }
    return commit(std::move(next), AtlasEditErrorCode::InvalidRect);
}

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::setPivot(std::string_view name,
                                                                     std::array<float, 2> pivot) {
    if (find(name) == nullptr) {
        return error(AtlasEditErrorCode::UnknownRegion, std::string(name));
    }
    auto next = m_atlas;
    for (auto &entry : next.regions) {
        if (entry.name == name) {
            entry.pivot = pivot;
        }
    }
    return commit(std::move(next), AtlasEditErrorCode::InvalidPivot);
}

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::setBorder(std::string_view name,
                                                                      std::array<std::uint32_t, 4> border) {
    if (find(name) == nullptr) {
        return error(AtlasEditErrorCode::UnknownRegion, std::string(name));
    }
    auto next = m_atlas;
    for (auto &entry : next.regions) {
        if (entry.name == name) {
            entry.border = border;
        }
    }
    return commit(std::move(next), AtlasEditErrorCode::InvalidBorder);
}

std::expected<void, AtlasEditError> SpriteAtlasEditorModel::setPhysics(std::string_view name, SpritePhysicsShape shape,
                                                                       std::array<float, 2> size) {
    if (find(name) == nullptr) {
        return error(AtlasEditErrorCode::UnknownRegion, std::string(name));
    }
    auto next = m_atlas;
    for (auto &entry : next.regions) {
        if (entry.name == name) {
            entry.physics_shape = shape;
            entry.physics_size = size;
        }
    }
    return commit(std::move(next), AtlasEditErrorCode::InvalidShape);
}

} // namespace star::editor
