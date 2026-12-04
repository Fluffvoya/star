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
