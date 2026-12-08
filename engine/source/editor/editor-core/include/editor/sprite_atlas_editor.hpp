#pragma once

#include "asset/sprite_atlas_asset.hpp"
#include "editor/export.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace star::editor {

enum class AtlasEditErrorCode : std::uint8_t {
    ParseFailed,
    UnknownRegion,
    DuplicateName,
    InvalidRect,
    InvalidPivot,
    InvalidBorder,
    InvalidShape,
};

struct AtlasEditError {
    AtlasEditErrorCode code;
    std::string detail;
};

// Headless slice editing behind the atlas panel. Every mutation validates the whole atlas and keeps
// the previous slices when it fails, so the panel can show the error and stay usable.
class STAR_EDITORCORE_API SpriteAtlasEditorModel final {
  public:
    [[nodiscard]] std::expected<void, AtlasEditError> open(std::string_view yaml);
    [[nodiscard]] std::expected<void, AtlasEditError> setAtlas(SpriteAtlasAsset atlas);

    [[nodiscard]] const SpriteAtlasAsset &getAtlas() const noexcept { return m_atlas; }
    [[nodiscard]] std::size_t regionCount() const noexcept { return m_atlas.regions.size(); }
    [[nodiscard]] bool isDirty() const noexcept { return m_dirty; }
    [[nodiscard]] std::expected<std::string, AtlasEditError> toYaml() const;

    [[nodiscard]] std::expected<void, AtlasEditError> addRegion(std::string name, std::array<std::uint32_t, 4> rect,
                                                                std::uint32_t page = 0);
    [[nodiscard]] std::expected<void, AtlasEditError> removeRegion(std::string_view name);
    [[nodiscard]] std::expected<void, AtlasEditError> renameRegion(std::string_view name, std::string next);
    [[nodiscard]] std::expected<void, AtlasEditError> setRect(std::string_view name, std::array<std::uint32_t, 4> rect);
    [[nodiscard]] std::expected<void, AtlasEditError> setPivot(std::string_view name, std::array<float, 2> pivot);
    [[nodiscard]] std::expected<void, AtlasEditError> setBorder(std::string_view name,
                                                                std::array<std::uint32_t, 4> border);
    [[nodiscard]] std::expected<void, AtlasEditError> setPhysics(std::string_view name, SpritePhysicsShape shape,
                                                                 std::array<float, 2> size);

  private:
    [[nodiscard]] std::expected<void, AtlasEditError> commit(SpriteAtlasAsset next, AtlasEditErrorCode code);
    [[nodiscard]] SpriteRegion *find(std::string_view name) noexcept;

    SpriteAtlasAsset m_atlas;
    bool m_dirty = false;
};

} // namespace star::editor
