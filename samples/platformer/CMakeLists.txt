if(NOT TARGET StarPhysics OR NOT TARGET StarSpriteShaders)
    return()
endif()

find_package(SDL3 3.2 REQUIRED CONFIG)
get_target_property(sprite_shaders StarSpriteShaders STAR_SPRITE_SPIRV)
set(assets ${sprite_shaders} "${CMAKE_CURRENT_SOURCE_DIR}/platformer.map"
    "${CMAKE_CURRENT_SOURCE_DIR}/player-animation.yaml")
set(input_asset "${CMAKE_CURRENT_SOURCE_DIR}/../gameplay-input.yaml")

add_executable(StarPlatformer main.cpp level.cpp level.hpp)
add_dependencies(StarPlatformer StarSpriteShaders)
target_link_libraries(StarPlatformer PRIVATE Star::Physics Star::Input Star::Renderer Star::Platform Star::Animation SDL3::SDL3)
set_target_properties(StarPlatformer PROPERTIES OUTPUT_NAME star-platformer LINK_DEPENDS "${assets};${input_asset}")
include("${PROJECT_SOURCE_DIR}/cmake/StarSamplePak.cmake")
list(GET sprite_shaders 0 sprite_vertex)
list(GET sprite_shaders 1 sprite_fragment)
star_sample_pak(StarPlatformer
    sprite-vertex.spv "${sprite_vertex}" sprite-fragment.spv "${sprite_fragment}"
    platformer-input.yaml "${input_asset}" platformer.map "${CMAKE_CURRENT_SOURCE_DIR}/platformer.map"
    player-animation.yaml "${CMAKE_CURRENT_SOURCE_DIR}/player-animation.yaml")
foreach(asset IN LISTS assets)
    add_custom_command(TARGET StarPlatformer POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${asset}" "$<TARGET_FILE_DIR:StarPlatformer>"
        VERBATIM)
endforeach()
add_custom_command(TARGET StarPlatformer POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${input_asset}" "$<TARGET_FILE_DIR:StarPlatformer>/platformer-input.yaml"
    VERBATIM)
