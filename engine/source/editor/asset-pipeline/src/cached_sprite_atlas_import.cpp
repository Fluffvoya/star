#include "asset-pipeline/cached_sprite_atlas_import.hpp"

#include "serialization/archive.hpp"

#include <utility>

namespace star::asset_pipeline {
namespace {

std::unexpected<CachedSpriteAtlasError> error(CachedSpriteAtlasErrorCode code, std::string detail) {
    return std::unexpected(CachedSpriteAtlasError{code, std::move(detail)});
}

} // namespace

std::expected<CachedSpriteAtlas, CachedSpriteAtlasError> importCachedSpriteAtlas(std::span<const std::byte> source,
                                                                                 const AssetMeta &meta,
                                                                                 std::string_view platform,
                                                                                 const DerivedDataCache &cache) {
    if (meta.importer != sprite_atlas_importer_name) {
        return error(CachedSpriteAtlasErrorCode::InvalidMeta, "Importer");
    }
    if (meta.importer_version != sprite_atlas_importer_version) {
        // A different importer version must not reuse payloads produced by another layout.
        return error(CachedSpriteAtlasErrorCode::InvalidMeta, "ImporterVersion");
    }
    const auto key = makeDerivedDataKey(source, meta, platform);
    if (!key) {
        return error(CachedSpriteAtlasErrorCode::InvalidMeta, "Cannot compute sprite atlas cache key");
    }
    const auto stored = cache.read(*key);
    if (!stored) {
        return error(CachedSpriteAtlasErrorCode::CacheIo, stored.error().path.string());
    }
    if (*stored) {
        const auto document = serialization::readBinary(**stored);
        if (document) {
            auto cached = readSpriteAtlas(*document);
            if (cached) {
                return CachedSpriteAtlas{std::move(*cached), *key, true};
            }
        }
    }
    const auto imported = importSpriteAtlas(source);
    if (!imported) {
        return error(CachedSpriteAtlasErrorCode::ImportFailed, imported.error().message);
    }
    const auto bytes = serialization::writeBinary(*imported);
    if (!bytes) {
        return error(CachedSpriteAtlasErrorCode::ImportFailed, "Cannot serialize sprite atlas");
    }
    if (const auto result = cache.store(*key, *bytes); !result) {
        return error(CachedSpriteAtlasErrorCode::CacheIo, result.error().path.string());
    }
    auto atlas = readSpriteAtlas(*imported);
    if (!atlas) {
        return error(CachedSpriteAtlasErrorCode::ImportFailed, atlas.error().path);
    }
    return CachedSpriteAtlas{std::move(*atlas), *key, false};
}

} // namespace star::asset_pipeline
