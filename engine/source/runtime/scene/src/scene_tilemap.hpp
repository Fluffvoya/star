#pragma once

#include "asset/asset_manager.hpp"
#include "asset/tilemap_asset.hpp"
#include "scene/world.hpp"

#include <fstream>

namespace star::scene_detail {

struct TilemapResources {
    TilemapAsset map;
    TilesetAsset palette;
};

inline std::expected<TilemapResources, SceneError> loadTilemapResources(const Scene &scene, Guid id,
                                                                        const std::filesystem::path &directory) {
    const auto load = [&](const std::string &name) -> std::expected<serialization::ArchiveDocument, SceneError> {
#if !defined(STAR_SCENE_PAK_ONLY)
        if (!directory.empty()) {
            std::ifstream file(directory / name, std::ios::binary);
            const std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            if (auto doc = serialization::readYaml(source)) {
                return std::move(*doc);
            }
            return std::unexpected(SceneError::InvalidComponent);
        }
#else
        static_cast<void>(directory);
#endif
        const auto guid = Guid::parse(std::string_view(name).substr(0, name.rfind('.')));
        auto *assets = scene.getWorld().getAssetManager();
        if (guid && assets) {
            if (const auto blob = assets->load(*guid)) {
                if (auto doc = serialization::readBinary(blob->getBytes())) {
                    return std::move(*doc);
                }
            }
        }
        return std::unexpected(SceneError::InvalidComponent);
    };
    const auto map_doc = load(id.toString() + ".tilemap");
    if (!map_doc) {
        return std::unexpected(map_doc.error());
    }
    auto map = readTilemap(*map_doc);
    if (!map) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto palette_doc = load(map->tileset);
    if (!palette_doc) {
        return std::unexpected(palette_doc.error());
    }
    auto palette = readTileset(*palette_doc);
    if (!palette || !tilesFitPalette(*map, *palette)) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    return TilemapResources{std::move(*map), std::move(*palette)};
}

} // namespace star::scene_detail
