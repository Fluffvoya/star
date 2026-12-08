#pragma once

#include "asset-pipeline/export.hpp"
#include "asset/sprite_atlas_asset.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace star::asset_pipeline {

inline constexpr std::string_view sprite_atlas_importer_name = "star::SpriteAtlasImporter";
inline constexpr std::uint32_t sprite_atlas_importer_version = 1;

struct SpriteAtlasImportError {
    std::string message;
};

// Parses the authored `.atlas` YAML and validates every page and region. The cooked form is the
// binary archive of the same document, so the runtime pays for the archive reader only.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<serialization::ArchiveDocument, SpriteAtlasImportError>
importSpriteAtlas(std::span<const std::byte> source);

} // namespace star::asset_pipeline
