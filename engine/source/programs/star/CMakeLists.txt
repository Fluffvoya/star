find_package(SDL3 3.2 REQUIRED CONFIG)
add_executable(StarTool main.cpp)
target_link_libraries(StarTool PRIVATE Star::EditorCore SDL3::SDL3)
set_target_properties(StarTool PROPERTIES OUTPUT_NAME star)
add_custom_target(StarPackageScripts
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:StarTool>/star-package"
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
