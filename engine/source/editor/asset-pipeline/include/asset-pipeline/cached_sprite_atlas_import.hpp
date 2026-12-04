#pragma once

#include "asset-pipeline/derived_data_cache.hpp"
#include "asset-pipeline/export.hpp"
#include "asset-pipeline/sprite_atlas_importer.hpp"

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace star::asset_pipeline {

enum class CachedSpriteAtlasErrorCode { InvalidMeta, CacheIo, ImportFailed };

struct CachedSpriteAtlasError {
    CachedSpriteAtlasErrorCode code;
    std::string detail;
};

struct CachedSpriteAtlas {
    SpriteAtlasAsset atlas;
    DerivedDataKey key;
    bool cache_hit;
};

// Caches the cooked binary archive keyed by the source hash, the importer version, the meta block
// and the platform. A cache entry that no longer reads back as a valid atlas is rebuilt.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<CachedSpriteAtlas, CachedSpriteAtlasError>
importCachedSpriteAtlas(std::span<const std::byte> source, const AssetMeta &meta, std::string_view platform,
                        const DerivedDataCache &cache);

} // namespace star::asset_pipeline
