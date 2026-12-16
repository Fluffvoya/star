cmake_minimum_required(VERSION 3.28)

option(STAR_BUILD_SAMPLES "Build sample programs" ON)
set(STAR_VULKAN AUTO CACHE STRING "Vulkan runtime: AUTO, ON or OFF")
set(STAR_MIMALLOC AUTO CACHE STRING "Allocator: AUTO, REQUIRED or OFF")
if(NOT STAR_VULKAN MATCHES "^(AUTO|ON|OFF)$" OR NOT STAR_MIMALLOC MATCHES "^(AUTO|REQUIRED|OFF)$")
    message(FATAL_ERROR "Invalid STAR_VULKAN or STAR_MIMALLOC mode")
endif()
if(CMAKE_HOST_APPLE AND STAR_VULKAN STREQUAL "ON")
    message(FATAL_ERROR "Vulkan requires Windows or Linux")
endif()
if(NOT CMAKE_HOST_APPLE AND NOT STAR_VULKAN STREQUAL "OFF")
    list(APPEND VCPKG_MANIFEST_FEATURES vulkan)
endif()
if(NOT STAR_MIMALLOC STREQUAL "OFF")
    list(APPEND VCPKG_MANIFEST_FEATURES allocator)
endif()
option(STAR_BUILD_ASSET_PIPELINE "Build source asset import and derived data tools" ON)
option(STAR_BUILD_EDITOR "Build the editor and its ImGui layer" ON)
option(STAR_BUILD_PHYSICS "Build the physics runtime with vcpkg dependencies" OFF)
option(STAR_BUILD_COACD "Enable the editor CoACD convex decomposition backend" ${STAR_BUILD_PHYSICS})
option(STAR_BUILD_D3D12 "Build the Windows D3D12 runtime" OFF)
option(STAR_BUILD_SKELETAL_ANIMATION "Build skeletal animation with ozz-animation" OFF)
option(STAR_BUILD_GAME_UI "Build retained-mode game UI" OFF)
if(STAR_BUILD_SAMPLES AND STAR_BUILD_PHYSICS)
    list(APPEND VCPKG_MANIFEST_FEATURES sample-math)
endif()
if(STAR_BUILD_GAME_UI AND NOT "game-ui" IN_LIST VCPKG_MANIFEST_FEATURES)
    list(APPEND VCPKG_MANIFEST_FEATURES game-ui)
endif()
if(STAR_BUILD_SKELETAL_ANIMATION AND NOT "skeletal-animation" IN_LIST VCPKG_MANIFEST_FEATURES)
    list(APPEND VCPKG_MANIFEST_FEATURES skeletal-animation)
endif()
if(STAR_BUILD_ASSET_PIPELINE AND NOT "asset-pipeline" IN_LIST VCPKG_MANIFEST_FEATURES)
    list(APPEND VCPKG_MANIFEST_FEATURES asset-pipeline)
endif()
if(STAR_BUILD_PHYSICS AND NOT "physics" IN_LIST VCPKG_MANIFEST_FEATURES)
    list(APPEND VCPKG_MANIFEST_FEATURES physics)
endif()
if(STAR_BUILD_ASSET_PIPELINE AND STAR_BUILD_COACD AND NOT "convex-decomposition" IN_LIST VCPKG_MANIFEST_FEATURES)
    list(APPEND VCPKG_MANIFEST_FEATURES convex-decomposition)
endif()
if(STAR_BUILD_D3D12 AND NOT "d3d12" IN_LIST VCPKG_MANIFEST_FEATURES)
    list(APPEND VCPKG_MANIFEST_FEATURES d3d12)
endif()

if(STAR_SHIPPING_DEPS AND (CMAKE_PREFIX_PATH OR NOT "$ENV{CMAKE_PREFIX_PATH}" STREQUAL ""))
    message(FATAL_ERROR "Remove inherited dependency prefixes for release builds")
endif()

project(StarEngine VERSION 0.1.0 DESCRIPTION "Star Engine" LANGUAGES C CXX)

if(STAR_BUILD_D3D12 AND NOT WIN32)
    message(FATAL_ERROR "STAR_BUILD_D3D12 requires Windows")
endif()

option(STAR_PORTABLE_SAMPLES "Present the two release samples with SDL instead of Vulkan" ${APPLE})
option(STAR_BUILD_TESTS "Build local tests" ON)
option(STAR_TEST_WINDOWS_VULKAN "Enable Windows Vulkan acceptance tests requiring a GPU and desktop" OFF)
option(STAR_TEST_D3D12 "Enable D3D12 acceptance tests requiring a Windows GPU and desktop" OFF)
option(STAR_TEST_METAL "Enable Metal acceptance tests requiring a macOS GPU and desktop" OFF)
option(STAR_TEST_VULKAN "Enable local GPU rendering smoke tests requiring a Vulkan device" OFF)
option(STAR_BUILD_HEADER_TOOL "Build StarHeaderTool" ON)
option(STAR_MONOLITHIC "Build engine modules as static libraries" OFF)
option(STAR_SHIPPING_DEPS "Use shipping dependency policy" OFF)

if(CMAKE_BUILD_TYPE MATCHES "^(Profile|Shipping)$" AND
   (NOT STAR_MONOLITHIC OR NOT STAR_SHIPPING_DEPS OR STAR_BUILD_EDITOR))
    message(FATAL_ERROR "Profile/Shipping require monolithic, locked dependencies and no editor")
endif()
if(STAR_SHIPPING_DEPS)
    if(NOT VCPKG_MANIFEST_MODE OR NOT VCPKG_MANIFEST_INSTALL OR STAR_SYSTEM_PORTS OR
       NOT VCPKG_TARGET_TRIPLET MATCHES "^(x64-windows-static-md|x64-mingw-static|x64-linux|arm64-osx)$" OR
       NOT VCPKG_MANIFEST_DIR STREQUAL CMAKE_SOURCE_DIR)
        message(FATAL_ERROR "Use the pinned vcpkg manifest and platform static triplet for release")
    endif()
endif()

get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(is_multi_config)
    set(CMAKE_CONFIGURATION_TYPES "Debug;Development;Profile;Shipping" CACHE STRING "Supported configurations" FORCE)
elseif(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Development CACHE STRING "Build configuration" FORCE)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

set(star_entt_dir "${CMAKE_CURRENT_SOURCE_DIR}/engine/source/third-party/entt")
if(NOT EXISTS "${star_entt_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Initialize the pinned EnTT dependency with git submodule update --init --recursive.")
endif()
add_subdirectory("${star_entt_dir}" EXCLUDE_FROM_ALL SYSTEM)

set(star_rapidyaml_dir "${CMAKE_CURRENT_SOURCE_DIR}/engine/source/third-party/rapidyaml")
if(NOT EXISTS "${star_rapidyaml_dir}/ext/c4core/cmake/c4Project.cmake")
    message(FATAL_ERROR "Initialize the pinned YAML dependency with git submodule update --init --recursive.")
endif()
block(SCOPE_FOR VARIABLES)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(BUILD_SHARED_LIBS OFF)
    set(RYML_INSTALL OFF)
    set(RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS ON)
    add_subdirectory("${star_rapidyaml_dir}" EXCLUDE_FROM_ALL)
endblock()
set_target_properties(ryml PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)

add_compile_definitions(
    $<$<CONFIG:Debug>:STAR_DEBUG=1>
    $<$<CONFIG:Development>:STAR_DEVELOPMENT=1>
    $<$<CONFIG:Profile>:STAR_PROFILE=1>
    $<$<CONFIG:Shipping>:STAR_SHIPPING=1>
)

if(MSVC)
    add_compile_options(
        /W4 /utf-8 $<$<COMPILE_LANGUAGE:CXX>:/permissive-> $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>
        $<$<CONFIG:Debug>:/Od>
        $<$<CONFIG:Development,Profile,Shipping>:/O2>
        $<$<NOT:$<CONFIG:Debug>>:/Oi>
    )
else()
    add_compile_options(
        -Wall -Wextra -Wpedantic -Wconversion -Wshadow $<$<COMPILE_LANGUAGE:CXX>:-Wnon-virtual-dtor>
        $<$<CONFIG:Debug>:-O0>
        $<$<CONFIG:Development,Profile>:-O2>
        $<$<CONFIG:Debug,Development,Profile>:-g>
        $<$<CONFIG:Shipping>:-O3>
    )
endif()

if(STAR_BUILD_TESTS)
    include(CTest)
endif()

if(STAR_TEST_WINDOWS_VULKAN AND (NOT WIN32 OR NOT STAR_BUILD_TESTS OR NOT BUILD_TESTING OR NOT STAR_BUILD_SAMPLES))
    message(FATAL_ERROR "STAR_TEST_WINDOWS_VULKAN requires Windows with tests and samples enabled")
endif()

if(STAR_TEST_D3D12 AND (NOT STAR_BUILD_D3D12 OR NOT STAR_BUILD_TESTS OR NOT BUILD_TESTING OR NOT STAR_BUILD_SAMPLES))
    message(FATAL_ERROR "STAR_TEST_D3D12 requires the D3D12 runtime, tests and samples")
endif()

if(STAR_TEST_METAL AND (NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR NOT STAR_BUILD_TESTS OR NOT BUILD_TESTING
                        OR NOT STAR_BUILD_SAMPLES))
    message(FATAL_ERROR "STAR_TEST_METAL requires macOS with tests and samples enabled")
endif()

if(STAR_TEST_VULKAN AND (NOT STAR_BUILD_TESTS OR NOT BUILD_TESTING OR NOT STAR_BUILD_SAMPLES))
    message(FATAL_ERROR "STAR_TEST_VULKAN requires tests and samples")
endif()

include(cmake/StarModule.cmake)
include(cmake/StarReflection.cmake)
include(cmake/dependencies/Providers.cmake)
include(cmake/Dependencies.cmake)
add_subdirectory(engine/source/runtime/core)
if((STAR_MIMALLOC STREQUAL "REQUIRED" OR (STAR_SHIPPING_DEPS AND STAR_MIMALLOC STREQUAL "AUTO"))
   AND NOT STAR_MIMALLOC_AVAILABLE)
    message(FATAL_ERROR "Requested mimalloc is unavailable for this ABI")
endif()
add_subdirectory(engine/source/runtime/reflection)
add_subdirectory(engine/source/runtime/serialization)
add_subdirectory(engine/source/runtime/rhi)
add_subdirectory(engine/source/runtime/jobs)
add_subdirectory(engine/source/runtime/asset)
add_subdirectory(engine/source/runtime/animation)
add_subdirectory(engine/source/runtime/renderer)
add_subdirectory(engine/source/runtime/platform)
add_subdirectory(engine/source/runtime/input)
if(STAR_BUILD_GAME_UI)
    add_subdirectory(engine/source/runtime/ui)
endif()
add_subdirectory(engine/source/runtime/audio)
if(STAR_BUILD_PHYSICS)
    add_subdirectory(engine/source/runtime/physics)
endif()
add_subdirectory(engine/source/runtime/scene)
if(NOT STAR_MONOLITHIC)
    get_property(runtime_modules GLOBAL PROPERTY STAR_RUNTIME_MODULES)
    configure_file(cmake/StarEngineConfig.cmake.in sdk/StarEngineConfig.cmake @ONLY)
    export(TARGETS ${runtime_modules} NAMESPACE Star:: FILE "${CMAKE_BINARY_DIR}/sdk/StarEngineTargets.cmake")
    install(TARGETS ${runtime_modules} EXPORT StarEngineTargets
        RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
    install(EXPORT StarEngineTargets NAMESPACE Star:: DESTINATION lib/cmake/StarEngine)
    install(FILES "${CMAKE_BINARY_DIR}/sdk/StarEngineConfig.cmake" DESTINATION lib/cmake/StarEngine)
endif()
add_subdirectory(engine/source/programs/star-game)
if(STAR_BUILD_ASSET_PIPELINE)
    add_subdirectory(engine/source/editor/asset-pipeline)
endif()

if(STAR_BUILD_EDITOR)
    add_subdirectory(engine/source/editor/editor-core)
    add_subdirectory(engine/source/editor/editor-ui)
    add_subdirectory(engine/source/programs/star-editor)
    if(STAR_BUILD_ASSET_PIPELINE)
        add_subdirectory(engine/source/programs/star)
        if(TARGET StarEditor)
            add_dependencies(StarEditor StarTool)
            target_compile_definitions(StarEditorUI PRIVATE STAR_EDITOR_PACKAGE=1)
        endif()
    endif()
endif()

if(STAR_BUILD_HEADER_TOOL)
    add_subdirectory(tools/star-header-tool)
endif()

if(STAR_BUILD_SAMPLES)
    add_subdirectory(samples/hello-window)
    add_subdirectory(samples/vulkan-mesh)
    add_subdirectory(samples/vulkan-forward)
    add_subdirectory(samples/scene-forward)
    add_subdirectory(samples/present-triangle)
    add_subdirectory(samples/platformer)
    add_subdirectory(samples/m8-showcase)
    add_subdirectory(samples/push-boxes)
    if(WIN32 AND TARGET StarPlatformerPackage AND TARGET StarPushBoxesPackage)
        add_custom_target(StarWindowsSampleKit
            COMMAND "${CMAKE_COMMAND}" "-Doutput_dir=${STAR_SAMPLE_PACKAGE_DIR}"
                -P "${PROJECT_SOURCE_DIR}/cmake/WindowsSampleKit.cmake"
            DEPENDS StarPlatformerPackage StarPushBoxesPackage
            VERBATIM)
    endif()
endif()

if(STAR_BUILD_TESTS AND BUILD_TESTING)
    add_subdirectory(tests)
endif()

if(STAR_SHIPPING_DEPS)
    starValidateImports("${CMAKE_SOURCE_DIR}")
endif()
