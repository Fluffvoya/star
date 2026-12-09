star_add_module(AssetPipeline asset-pipeline
    include/asset-pipeline/asset_database.hpp
    include/asset-pipeline/audio_importer.hpp
    include/asset-pipeline/cached_audio_import.hpp
    include/asset-pipeline/cached_sprite_atlas_import.hpp
    include/asset-pipeline/cook_plan.hpp
    include/asset-pipeline/sprite_atlas_importer.hpp
    include/asset-pipeline/convex_decomposition.hpp
    include/asset-pipeline/derived_data_cache.hpp
    include/asset-pipeline/texture_importer.hpp
    include/asset-pipeline/texture_compress.hpp
    include/asset-pipeline/cached_texture_import.hpp
    include/asset-pipeline/model_importer.hpp
    include/asset-pipeline/cached_model_import.hpp
    src/asset_database.cpp
    src/audio_importer.cpp
    src/cached_audio_import.cpp
    src/cached_sprite_atlas_import.cpp
    src/cook_plan.cpp
    src/sprite_atlas_importer.cpp
    src/convex_decomposition.cpp
    src/derived_data_cache.cpp
    src/texture_importer.cpp
    src/texture_compress.cpp
    src/cached_texture_import.cpp
    src/model_importer.cpp
    src/cached_model_import.cpp
    src/gltf_importer.cpp
)

target_link_libraries(StarAssetPipeline PUBLIC Star::Core Star::Serialization Star::Asset)
if(STAR_BUILD_SKELETAL_ANIMATION)
    find_package(ozz-animation CONFIG REQUIRED)
    target_sources(StarAssetPipeline PRIVATE include/asset-pipeline/skeletal_cook.hpp
        include/asset-pipeline/skinned_model_importer.hpp src/skeletal_cook.cpp src/skin_import_internal.hpp)
    target_compile_definitions(StarAssetPipeline PRIVATE STAR_WITH_SKELETAL_IMPORT=1)
    target_include_directories(StarAssetPipeline PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/runtime/animation/src")
    target_link_libraries(StarAssetPipeline PRIVATE ozz::ozz_animation_offline)
endif()
if(STAR_BUILD_COACD)
    find_package(CoACD CONFIG REQUIRED)
    target_compile_definitions(StarAssetPipeline PRIVATE STAR_WITH_COACD=1)
    target_link_libraries(StarAssetPipeline PRIVATE CoACD::coacd)
endif()
target_include_directories(StarAssetPipeline SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/third-party/stb")

find_package(xxHash 0.8 CONFIG QUIET)
if(TARGET xxHash::xxhash)
    target_link_libraries(StarAssetPipeline PRIVATE xxHash::xxhash)
else()
    find_path(STAR_XXHASH_INCLUDE_DIR NAMES xxhash.h REQUIRED)
    find_library(STAR_XXHASH_LIBRARY NAMES xxhash REQUIRED)
    target_include_directories(StarAssetPipeline PRIVATE "${STAR_XXHASH_INCLUDE_DIR}")
    target_link_libraries(StarAssetPipeline PRIVATE "${STAR_XXHASH_LIBRARY}")
endif()

set(star_ufbx_dir "${PROJECT_SOURCE_DIR}/engine/source/third-party/ufbx")
add_library(StarUfbx OBJECT "${star_ufbx_dir}/ufbx.c")
target_include_directories(StarUfbx SYSTEM INTERFACE "${star_ufbx_dir}")
set_target_properties(StarUfbx PROPERTIES C_VISIBILITY_PRESET hidden)
target_link_libraries(StarAssetPipeline PRIVATE StarUfbx)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64"
   AND NOT CMAKE_CROSSCOMPILING AND NOT CMAKE_TOOLCHAIN_FILE AND IS_DIRECTORY "$ENV{VCPKG_ROOT}/installed/x64-linux")
    find_package(fastgltf CONFIG QUIET)
    if(NOT fastgltf_FOUND)
        block()
            list(PREPEND CMAKE_PREFIX_PATH "$ENV{VCPKG_ROOT}/installed/x64-linux")
            find_package(fastgltf CONFIG REQUIRED)
        endblock()
    endif()
else()
    find_package(fastgltf CONFIG REQUIRED)
endif()
target_link_libraries(StarAssetPipeline PRIVATE fastgltf::fastgltf)
