#include "asset-pipeline/sprite_atlas_importer.hpp"

#include "serialization/archive.hpp"

#include <utility>

namespace star::asset_pipeline {

std::expected<serialization::ArchiveDocument, SpriteAtlasImportError>
importSpriteAtlas(std::span<const std::byte> source) {
    if (source.empty()) {
        return std::unexpected(SpriteAtlasImportError{"Empty sprite atlas source"});
    }
    const auto document = serialization::readYaml({reinterpret_cast<const char *>(source.data()), source.size()});
    if (!document) {
        return std::unexpected(SpriteAtlasImportError{"Cannot parse sprite atlas YAML"});
    }
    // Reading validates the whole document, so a bad region never reaches the cache.
    const auto atlas = readSpriteAtlas(*document);
    if (!atlas) {
        return std::unexpected(SpriteAtlasImportError{atlas.error().path});
    }
    return *document;
}

} // namespace star::asset_pipeline
