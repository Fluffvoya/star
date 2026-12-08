#include "asset-pipeline/audio_importer.hpp"

namespace star::asset_pipeline {

std::expected<ImportedAudioClip, AudioImportError> importAudioClip(std::span<const std::byte> source) {
    auto clip = readAudioClipSource(source);
    if (!clip) {
        switch (clip.error()) {
        case AudioClipAssetError::EmptyPayload:
            return std::unexpected(AudioImportError{"Audio source is empty"});
        case AudioClipAssetError::InvalidHeader:
        case AudioClipAssetError::UnsupportedVersion:
        case AudioClipAssetError::TruncatedPayload:
            break;
        }
        return std::unexpected(AudioImportError{"Audio source cannot be read"});
    }
    if (clip->format == AudioClipFormat::Unknown) {
        // The payload is still usable when the container is not recognised, but the pipeline
        // reports it so a mislabelled file does not silently reach a build.
        return std::unexpected(AudioImportError{"Unsupported audio container"});
    }
    return std::move(*clip);
}

} // namespace star::asset_pipeline
