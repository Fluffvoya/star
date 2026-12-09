star_add_module(Asset asset
    include/asset/asset_manager.hpp
    include/asset/audio_clip_asset.hpp
    include/asset/material.hpp
    include/asset/texture_asset.hpp
    include/asset/model_asset.hpp
    include/asset/pak.hpp
    include/asset/shader_variants.hpp
    include/asset/skinned_model.hpp
    include/asset/sprite_atlas_asset.hpp
    include/asset/tilemap_asset.hpp
    src/asset_binary.hpp
    src/asset_manager.cpp
    src/audio_clip_asset.cpp
    src/material.cpp
    src/texture_asset.cpp
    src/model_asset.cpp
    src/pak.cpp
    src/shader_variants.cpp
    src/skinned_model.cpp
    src/sprite_atlas_asset.cpp
    src/tilemap_asset.cpp
)

target_link_libraries(StarAsset PUBLIC Star::Core Star::Serialization PRIVATE Star::Jobs)

find_package(zstd CONFIG QUIET)
find_package(lz4 CONFIG QUIET)
find_package(xxHash 0.8 CONFIG QUIET)
if(TARGET xxHash::xxhash)
    target_link_libraries(StarAsset PRIVATE xxHash::xxhash)
else()
    find_path(STAR_XXHASH_INCLUDE_DIR NAMES xxhash.h REQUIRED)
    find_library(STAR_XXHASH_LIBRARY NAMES xxhash REQUIRED)
    target_include_directories(StarAsset PRIVATE "${STAR_XXHASH_INCLUDE_DIR}")
    target_link_libraries(StarAsset PRIVATE "${STAR_XXHASH_LIBRARY}")
endif()
if(TARGET zstd::libzstd_static)
    set(star_zstd zstd::libzstd_static)
elseif(TARGET zstd::libzstd_shared)
    set(star_zstd zstd::libzstd_shared)
elseif(TARGET zstd::libzstd)
    set(star_zstd zstd::libzstd)
else()
    find_path(STAR_ZSTD_INCLUDE_DIR NAMES zstd.h REQUIRED)
    find_library(star_zstd NAMES zstd REQUIRED)
    target_include_directories(StarAsset PRIVATE "${STAR_ZSTD_INCLUDE_DIR}")
endif()
if(TARGET lz4::lz4)
    set(star_lz4 lz4::lz4)
else()
    find_path(STAR_LZ4_INCLUDE_DIR NAMES lz4.h REQUIRED)
    find_library(star_lz4 NAMES lz4 REQUIRED)
    target_include_directories(StarAsset PRIVATE "${STAR_LZ4_INCLUDE_DIR}")
endif()
target_link_libraries(StarAsset PRIVATE Star::Platform ${star_zstd} ${star_lz4})
