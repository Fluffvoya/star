star_add_module(EditorCore editor
    include/editor/document.hpp
    include/editor/file_io.hpp
    include/editor/command.hpp
    include/editor/project.hpp
    include/editor/sprite_atlas_editor.hpp
    include/editor/texture_preview.hpp
    src/document.cpp
    src/commands.cpp
    src/file_io.cpp
    src/project.cpp
    src/sprite_atlas_editor.cpp
    src/texture_preview.cpp
)

target_link_libraries(StarEditorCore PUBLIC Star::Core Star::Scene Star::Serialization Star::Asset)
target_compile_definitions(StarEditorCore PRIVATE STAR_ENGINE_VERSION="${PROJECT_VERSION}")

if(STAR_BUILD_ASSET_PIPELINE)
    include("${PROJECT_SOURCE_DIR}/cmake/StarSlang.cmake")
    option(STAR_COOK_D3D12 "Package native DXIL shaders with Windows games" ${STAR_BUILD_D3D12})
    if(STAR_SLANGC)
        find_package(SDL3 3.2 REQUIRED CONFIG)
        target_link_libraries(StarEditorCore PRIVATE SDL3::SDL3)
        target_compile_definitions(StarEditorCore PRIVATE STAR_COOK_SLANGC="${STAR_SLANGC}"
            $<$<BOOL:${STAR_COOK_D3D12}>:STAR_COOK_DXIL=1>)
    endif()
    target_sources(StarEditorCore PRIVATE include/editor/project_cook.hpp src/project_cook.cpp src/cook_assets.cpp)
    target_compile_definitions(StarEditorCore PUBLIC STAR_WITH_PROJECT_COOK=1)
    target_link_libraries(StarEditorCore PUBLIC Star::AssetPipeline)
    target_link_libraries(StarEditorCore PRIVATE Star::Platform Star::Animation Star::Input)
    if(TARGET StarUI)
        target_compile_definitions(StarEditorCore PRIVATE STAR_COOK_UI=1)
        target_link_libraries(StarEditorCore PRIVATE Star::UI)
    endif()
    if(STAR_BUILD_SKELETAL_ANIMATION)
        target_compile_definitions(StarEditorCore PRIVATE STAR_COOK_SKELETAL=1)
    endif()
endif()
