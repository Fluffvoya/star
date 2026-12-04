#pragma once

#include "asset-pipeline/export.hpp"
#include "asset/audio_clip_asset.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace star::asset_pipeline {

// Bumped when the produced payload changes shape, so cached entries are rebuilt.
inline constexpr std::uint32_t audio_importer_version = 1;
inline constexpr std::string_view audio_importer_name = "star::AudioImporter";

using ImportedAudioClip = star::AudioClipAsset;

struct AudioImportError {
    std::string message;
};

// Keeps the encoded container and reads sample rate and channel count from its header.
// Metadata that cannot be read is left at zero instead of failing the import.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<ImportedAudioClip, AudioImportError>
importAudioClip(std::span<const std::byte> source);

} // namespace star::asset_pipeline
