star_add_module(UI ui
    include/ui/ui_document.hpp
    src/ui_document.cpp
    src/ui_style.cpp
)

find_package(yoga CONFIG REQUIRED)
target_link_libraries(StarUI PUBLIC Star::Core Star::Platform Star::Serialization PRIVATE yoga::yogacore)
