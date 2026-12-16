star_add_module(UI ui
    include/ui/ui_document.hpp
    include/ui/ui_text.hpp
    src/ui_document.cpp
    src/ui_style.cpp
    src/ui_text.cpp
)

target_link_libraries(StarUI PUBLIC Star::Core Star::Platform Star::Serialization
    PRIVATE yoga::yogacore ${star_freetype} harfbuzz::harfbuzz msdfgen::msdfgen-core)
