#include "asset-pipeline/cached_audio_import.hpp"

#include <utility>

namespace star::asset_pipeline {
namespace {

std::unexpected<CachedAudioError> error(CachedAudioErrorCode code, std::string detail) {
    return std::unexpected(CachedAudioError{code, std::move(detail)});
}

} // namespace

std::expected<CachedAudioClip, CachedAudioError> importCachedAudioClip(std::span<const std::byte> source,
                                                                       const AssetMeta &meta, std::string_view platform,
                                                                       const DerivedDataCache &cache) {
    if (meta.importer != audio_importer_name) {
        return error(CachedAudioErrorCode::InvalidMeta, "Importer");
    }
    if (meta.importer_version != audio_importer_version) {
        // A different importer version must not reuse payloads produced by another layout.
        return error(CachedAudioErrorCode::InvalidMeta, "ImporterVersion");
    }
    const auto key = makeDerivedDataKey(source, meta, platform);
    if (!key) {
        return error(CachedAudioErrorCode::InvalidMeta, "Cannot compute audio cache key");
    }
    const auto stored = cache.read(*key);
    if (!stored) {
        return error(CachedAudioErrorCode::CacheIo, stored.error().path.string());
    }
    if (*stored) {
        auto cached = readAudioClipAsset(**stored);
        if (cached && cached->encoded.size() == source.size()) {
            return CachedAudioClip{std::move(*cached), *key, true};
        }
    }
    auto imported = importAudioClip(source);
    if (!imported) {
        return error(CachedAudioErrorCode::ImportFailed, std::move(imported.error().message));
    }
    const auto bytes = writeAudioClipAsset(*imported);
    if (!bytes) {
        return error(CachedAudioErrorCode::ImportFailed, "Cannot serialize audio clip");
    }
    if (const auto result = cache.store(*key, *bytes); !result) {
        return error(CachedAudioErrorCode::CacheIo, result.error().path.string());
    }
    return CachedAudioClip{std::move(*imported), *key, false};
}

} // namespace star::asset_pipeline
