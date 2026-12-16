star_add_module(Renderer renderer
    include/renderer/forward_renderer.hpp
    include/renderer/pixel_perfect_camera.hpp
    include/renderer/render_scene.hpp
    include/renderer/sprite_atlas.hpp
    include/renderer/sprite_mesh.hpp
    include/renderer/sprite_renderer.hpp
    include/renderer/tile_map.hpp
    src/forward_renderer.cpp
    src/pixel_perfect_camera.cpp
    src/sprite_atlas.cpp
    src/sprite_mesh.cpp
    src/sprite_mesh_internal.hpp
    src/sprite_renderer.cpp
    src/tile_map.cpp
)

target_link_libraries(StarRenderer PUBLIC Star::Asset Star::RHI)

if(TARGET StarVulkanRuntime)
    target_sources(StarRenderer PRIVATE src/environment.cpp src/environment.hpp)
    target_link_libraries(StarRenderer PRIVATE StarVulkanRuntime)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT STAR_MONOLITHIC)
        target_link_options(StarRenderer PRIVATE "LINKER:--exclude-libs,libvolk.a")
    endif()
    target_include_directories(StarRenderer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    target_compile_definitions(StarRenderer PRIVATE STAR_FORWARD_VULKAN=1)

    include("${PROJECT_SOURCE_DIR}/cmake/StarSlang.cmake")
    if(STAR_SLANGC)
        set(shader "${CMAKE_CURRENT_SOURCE_DIR}/shaders/forward.slang")
        set(vertex "${CMAKE_CURRENT_BINARY_DIR}/forward-vertex.spv")
        set(fragment "${CMAKE_CURRENT_BINARY_DIR}/forward-fragment.spv")
        set(unlit "${CMAKE_CURRENT_BINARY_DIR}/forward-unlit.spv")
        set(cluster "${CMAKE_CURRENT_BINARY_DIR}/forward-cluster.spv")
        star_compile_slang_spirv("${vertex}" "${shader}" vertexMain vertex)
        star_compile_slang_spirv("${fragment}" "${shader}" fragmentMain fragment)
        star_compile_slang_spirv("${unlit}" "${shader}" unlitMain fragment)
        star_compile_slang_spirv("${cluster}" "${shader}" clusterMain compute)
        add_custom_target(StarForwardShaders DEPENDS "${vertex}" "${fragment}" "${unlit}" "${cluster}")
        add_dependencies(StarRenderer StarForwardShaders)
        set_property(TARGET StarForwardShaders PROPERTY STAR_FORWARD_SPIRV "${vertex};${fragment};${unlit};${cluster}")

        set(sprite_shader "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sprite.slang")
        set(sprite_vertex "${CMAKE_CURRENT_BINARY_DIR}/sprite-vertex.spv")
        set(sprite_fragment "${CMAKE_CURRENT_BINARY_DIR}/sprite-fragment.spv")
        star_compile_slang_spirv("${sprite_vertex}" "${sprite_shader}" vertexMain vertex)
        star_compile_slang_spirv("${sprite_fragment}" "${sprite_shader}" fragmentMain fragment)
        if(WIN32)
            set(dx_vertex "${CMAKE_CURRENT_BINARY_DIR}/sprite-vertex.dxbc")
            set(dx_fragment "${CMAKE_CURRENT_BINARY_DIR}/sprite-fragment.dxbc")
            star_compile_slang("${dx_vertex}" "${sprite_shader}" vertexMain vertex d3d11)
            star_compile_slang("${dx_fragment}" "${sprite_shader}" fragmentMain fragment d3d11)
        endif()
        add_custom_target(StarSpriteShaders DEPENDS "${sprite_vertex}" "${sprite_fragment}" ${dx_vertex} ${dx_fragment})
        if(WIN32)
            set_property(TARGET StarSpriteShaders PROPERTY STAR_SPRITE_DXBC "${dx_vertex};${dx_fragment}")
        endif()
        add_dependencies(StarRenderer StarSpriteShaders)
        set_property(TARGET StarSpriteShaders PROPERTY STAR_SPRITE_SPIRV "${sprite_vertex};${sprite_fragment}")
    endif()
endif()
