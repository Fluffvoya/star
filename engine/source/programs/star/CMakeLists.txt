add_executable(StarTool main.cpp)
target_link_libraries(StarTool PRIVATE Star::EditorCore)
set_target_properties(StarTool PROPERTIES OUTPUT_NAME star)
