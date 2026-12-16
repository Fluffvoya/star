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

target_link_libraries(StarAsset PRIVATE Star::Platform StarDeps::XXHash StarDeps::Zstd StarDeps::LZ4)
