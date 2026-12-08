if(NOT STAR_SLANGC)
    message(STATUS "Star: present-triangle requires slangc")
    return()
endif()

include("${PROJECT_SOURCE_DIR}/cmake/StarSlang.cmake")
set(triangle_shader "${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.slang")
set(triangle_vertex "${CMAKE_CURRENT_BINARY_DIR}/triangle-vertex.spv")
set(triangle_fragment "${CMAKE_CURRENT_BINARY_DIR}/triangle-fragment.spv")
star_compile_slang_spirv("${triangle_vertex}" "${triangle_shader}" vertexMain vertex)
star_compile_slang_spirv("${triangle_fragment}" "${triangle_shader}" fragmentMain fragment)
add_custom_target(StarPresentTriangleShaders DEPENDS "${triangle_vertex}" "${triangle_fragment}")

set(triangle_d3d12_vertex "${CMAKE_CURRENT_BINARY_DIR}/triangle-vertex.dxil")
set(triangle_d3d12_fragment "${CMAKE_CURRENT_BINARY_DIR}/triangle-fragment.dxil")
star_compile_slang("${triangle_d3d12_vertex}" "${triangle_shader}" vertexMain vertex d3d12)
star_compile_slang("${triangle_d3d12_fragment}" "${triangle_shader}" fragmentMain fragment d3d12)
add_custom_target(StarPresentTriangleD3D12Shaders DEPENDS "${triangle_d3d12_vertex}" "${triangle_d3d12_fragment}")

set(triangle_metal_vertex "${CMAKE_CURRENT_BINARY_DIR}/triangle-vertex.metal")
set(triangle_metal_fragment "${CMAKE_CURRENT_BINARY_DIR}/triangle-fragment.metal")
star_compile_slang("${triangle_metal_vertex}" "${triangle_shader}" vertexMain vertex metal)
star_compile_slang("${triangle_metal_fragment}" "${triangle_shader}" fragmentMain fragment metal)
add_custom_target(StarPresentTriangleMetalShaders DEPENDS "${triangle_metal_vertex}" "${triangle_metal_fragment}")

add_executable(StarPresentTriangle main.cpp)
target_link_libraries(StarPresentTriangle PRIVATE Star::RHI Star::Platform Star::Core)
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    add_dependencies(StarPresentTriangle StarPresentTriangleMetalShaders)
    set(triangle_shaders "${triangle_metal_vertex}" "${triangle_metal_fragment}")
else()
    add_dependencies(StarPresentTriangle StarPresentTriangleShaders)
    set(triangle_shaders "${triangle_vertex}" "${triangle_fragment}")
endif()
if(STAR_BUILD_D3D12)
    add_dependencies(StarPresentTriangle StarPresentTriangleD3D12Shaders)
    list(APPEND triangle_shaders "${triangle_d3d12_vertex}" "${triangle_d3d12_fragment}")
endif()
set_target_properties(StarPresentTriangle PROPERTIES
    OUTPUT_NAME star-present-triangle
    LINK_DEPENDS "${triangle_shaders}"
)
foreach(shader IN LISTS triangle_shaders)
    add_custom_command(TARGET StarPresentTriangle POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${shader}" "$<TARGET_FILE_DIR:StarPresentTriangle>"
        VERBATIM)
endforeach()
