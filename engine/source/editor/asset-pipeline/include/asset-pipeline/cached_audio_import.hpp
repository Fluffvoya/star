#pragma once

#include "asset-pipeline/audio_importer.hpp"
#include "asset-pipeline/derived_data_cache.hpp"
#include "asset-pipeline/export.hpp"

#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace star::asset_pipeline {

enum class CachedAudioErrorCode { InvalidMeta, CacheIo, ImportFailed };

struct CachedAudioError {
    CachedAudioErrorCode code;
    std::string detail;
};

struct CachedAudioClip {
    ImportedAudioClip clip;
    DerivedDataKey key;
    bool cache_hit;
};

// The cache key covers the source hash, the `.meta` document (importer name and version included)
// and the target platform, matching the texture and model importers.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<CachedAudioClip, CachedAudioError>
importCachedAudioClip(std::span<const std::byte> source, const AssetMeta &meta, std::string_view platform,
                      const DerivedDataCache &cache);

} // namespace star::asset_pipeline
