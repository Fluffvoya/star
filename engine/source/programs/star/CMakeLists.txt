add_executable(StarTool main.cpp native_project.cpp)
target_compile_definitions(StarTool PRIVATE STAR_MODULE_SUFFIX="${CMAKE_SHARED_MODULE_SUFFIX}"
    STAR_SDK_CONFIGURATION="$<CONFIG>")
target_link_libraries(StarTool PRIVATE Star::EditorCore Star::Platform Star::Scene SDL3::SDL3)
set_target_properties(StarTool PROPERTIES OUTPUT_NAME star)
add_custom_target(StarPackageScripts
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/templates" "$<TARGET_FILE_DIR:StarTool>/star-package/templates"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PROJECT_SOURCE_DIR}/samples/starter/starter.starproject"
        "${PROJECT_SOURCE_DIR}/samples/starter/Content/start.scene"
        "${PROJECT_SOURCE_DIR}/samples/starter/Content/start.scene.meta"
        "$<TARGET_FILE_DIR:StarTool>/star-package/templates"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:StarTool>/star-package/dependencies"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PROJECT_SOURCE_DIR}/cmake/dependencies/PackageManifest.cmake"
        "$<TARGET_FILE_DIR:StarTool>/star-package/dependencies"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PROJECT_SOURCE_DIR}/cmake/PackageWindowsGame.cmake"
        "${PROJECT_SOURCE_DIR}/cmake/PackageUnixGame.cmake"
        "${PROJECT_SOURCE_DIR}/LICENSE"
        "$<TARGET_FILE_DIR:StarTool>/star-package"
    VERBATIM)
add_dependencies(StarTool StarPackageScripts)
if(TARGET StarForwardShaders)
    get_target_property(forward_shaders StarForwardShaders STAR_FORWARD_SPIRV)
    add_custom_target(StarPackageShaders
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:StarTool>/star-package"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${forward_shaders} "$<TARGET_FILE_DIR:StarTool>/star-package"
        VERBATIM)
    add_dependencies(StarPackageShaders StarForwardShaders)
    add_dependencies(StarTool StarPackageShaders)
    target_compile_definitions(StarTool PRIVATE STAR_PACKAGE_SPIRV=1)
endif()

include("${PROJECT_SOURCE_DIR}/cmake/StarSlang.cmake")
if(STAR_SLANGC)
    set(scene_shader "${PROJECT_SOURCE_DIR}/engine/source/runtime/renderer/shaders/native_scene.slang")
    set(native_shaders)
    foreach(backend IN ITEMS metal d3d12)
        if(backend STREQUAL "d3d12")
            if(NOT STAR_COOK_D3D12)
                continue()
            endif()
            set(ext dxil)
            target_compile_definitions(StarTool PRIVATE STAR_PACKAGE_DXIL=1)
        else()
            set(ext metal)
            target_compile_definitions(StarTool PRIVATE STAR_PACKAGE_MSL=1)
        endif()
        set(vertex "${CMAKE_CURRENT_BINARY_DIR}/scene-vertex.${ext}")
        set(fragment "${CMAKE_CURRENT_BINARY_DIR}/scene-fragment.${ext}")
        set(masked "${CMAKE_CURRENT_BINARY_DIR}/scene-masked.${ext}")
        star_compile_slang("${vertex}" "${scene_shader}" vertexMain vertex ${backend})
        star_compile_slang("${fragment}" "${scene_shader}" fragmentMain fragment ${backend})
        star_compile_slang("${masked}" "${scene_shader}" fragmentMain fragment ${backend} -DSTAR_MASKED)
        list(APPEND native_shaders "${vertex}" "${fragment}" "${masked}")
    endforeach()
    add_custom_target(StarNativeGameShaders
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:StarTool>/star-package"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${native_shaders} "$<TARGET_FILE_DIR:StarTool>/star-package"
        DEPENDS ${native_shaders}
        VERBATIM)
    add_dependencies(StarTool StarNativeGameShaders)
endif()
