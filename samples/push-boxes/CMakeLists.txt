if(NOT TARGET StarPhysics OR (NOT STAR_PORTABLE_SAMPLES AND NOT TARGET StarSpriteShaders))
    return()
endif()

find_package(glm CONFIG REQUIRED)
find_package(SDL3 3.2 REQUIRED CONFIG)
if(NOT STAR_PORTABLE_SAMPLES)
    include("${PROJECT_SOURCE_DIR}/cmake/StarSlang.cmake")
    set(shader "${CMAKE_CURRENT_SOURCE_DIR}/level.slang")
    set(vertex "${CMAKE_CURRENT_BINARY_DIR}/push-boxes-vertex.spv")
    set(fragment "${CMAKE_CURRENT_BINARY_DIR}/push-boxes-fragment.spv")
    star_compile_slang_spirv("${vertex}" "${shader}" vertexMain vertex)
    star_compile_slang_spirv("${fragment}" "${shader}" fragmentMain fragment)
    add_custom_target(StarPushBoxesShaders DEPENDS "${vertex}" "${fragment}")

    set(compiled_shaders push-boxes-vertex.spv "${vertex}" push-boxes-fragment.spv "${fragment}")
endif()
add_executable(StarPushBoxes main.cpp box_painter.cpp box_painter.hpp)
if(NOT STAR_PORTABLE_SAMPLES)
    add_dependencies(StarPushBoxes StarPushBoxesShaders)
endif()
target_link_libraries(StarPushBoxes PRIVATE Star::Asset Star::Audio Star::Physics Star::Input Star::RHI Star::Platform glm::glm SDL3::SDL3)
set(assets "${vertex}" "${fragment}")
set(input_asset "${CMAKE_CURRENT_SOURCE_DIR}/../gameplay-input.yaml")
set_target_properties(StarPushBoxes PROPERTIES OUTPUT_NAME star-push-boxes LINK_DEPENDS "${assets};${input_asset}")
include("${PROJECT_SOURCE_DIR}/cmake/StarSamplePak.cmake")
star_sample_pak(StarPushBoxes ${compiled_shaders}
    push-boxes-input.yaml "${input_asset}")
foreach(asset IN LISTS assets)
    add_custom_command(TARGET StarPushBoxes POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${asset}" "$<TARGET_FILE_DIR:StarPushBoxes>"
        VERBATIM)
endforeach()
add_custom_command(TARGET StarPushBoxes POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${input_asset}" "$<TARGET_FILE_DIR:StarPushBoxes>/push-boxes-input.yaml"
    VERBATIM)
