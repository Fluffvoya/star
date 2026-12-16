if(NOT TARGET StarUI OR NOT TARGET StarAssetPipeline OR
   NOT STAR_BUILD_SKELETAL_ANIMATION OR NOT TARGET StarSpriteShaders OR CMAKE_CROSSCOMPILING)
    return()
endif()

add_executable(StarSignalRunCook cook.cpp)
target_link_libraries(StarSignalRunCook PRIVATE Star::AssetPipeline)
set_target_properties(StarSignalRunCook PROPERTIES OUTPUT_NAME star-signal-run-cook)

set(asset_dir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/signal-run")
file(MAKE_DIRECTORY "${asset_dir}")
set(cooked_assets "${asset_dir}/runner.ssk" "${asset_dir}/idle.san" "${asset_dir}/walk.san")
add_custom_command(OUTPUT ${cooked_assets}
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${asset_dir}"
    COMMAND StarSignalRunCook "${asset_dir}"
    DEPENDS StarSignalRunCook
    VERBATIM)

set(ui_assets main.ui settings.ui hud.ui screens.uss en.yaml zh-cn.yaml)
foreach(asset IN LISTS ui_assets)
    add_custom_command(OUTPUT "${asset_dir}/${asset}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${asset_dir}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/${asset}" "${asset_dir}/${asset}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${asset}"
        VERBATIM)
    list(APPEND sample_assets "${asset_dir}/${asset}")
endforeach()

include("${PROJECT_SOURCE_DIR}/cmake/StarSlang.cmake")
get_target_property(sprite_shaders StarSpriteShaders STAR_SPRITE_SPIRV)
list(GET sprite_shaders 0 sprite_vertex)
set(msdf "${asset_dir}/ui-msdf.spv")
star_compile_slang_spirv("${msdf}" "${PROJECT_SOURCE_DIR}/engine/source/runtime/renderer/shaders/sprite.slang"
    fragmentMsdf fragment)
set(vertex_copy "${asset_dir}/sprite-vertex.spv")
add_custom_command(OUTPUT "${vertex_copy}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${sprite_vertex}" "${vertex_copy}"
    DEPENDS "${sprite_vertex}"
    VERBATIM)
add_custom_target(StarSignalRunAssets DEPENDS ${cooked_assets} ${sample_assets} "${msdf}" "${vertex_copy}")
add_dependencies(StarSignalRunAssets StarSpriteShaders)

add_executable(StarSignalRun main.cpp)
target_link_libraries(StarSignalRun PRIVATE Star::Animation Star::UI Star::Renderer Star::Platform)
target_compile_definitions(StarSignalRun PRIVATE
    "STAR_SIGNAL_RUN_DEFAULT_FONT=\"${PROJECT_SOURCE_DIR}/engine/source/third-party/imgui/misc/fonts/DroidSans.ttf\"")
add_dependencies(StarSignalRun StarSignalRunAssets)
set_target_properties(StarSignalRun PROPERTIES OUTPUT_NAME star-signal-run)
