star_add_module(UI ui
    include/ui/ui_document.hpp
    include/ui/ui_text.hpp
    src/ui_document.cpp
    src/ui_style.cpp
    src/ui_text.cpp
)

find_package(yoga CONFIG REQUIRED)
find_package(freetype CONFIG QUIET)
if(TARGET freetype)
    set(star_freetype freetype)
else()
    find_package(Freetype REQUIRED)
    set(star_freetype Freetype::Freetype)
endif()
find_package(harfbuzz CONFIG REQUIRED)
find_package(msdfgen CONFIG REQUIRED)
target_link_libraries(StarUI PUBLIC Star::Core Star::Platform Star::Serialization
    PRIVATE yoga::yogacore ${star_freetype} harfbuzz::harfbuzz msdfgen::msdfgen-core)
