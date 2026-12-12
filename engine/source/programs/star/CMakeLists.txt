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
