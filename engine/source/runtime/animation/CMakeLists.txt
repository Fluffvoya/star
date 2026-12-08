star_add_module(Animation animation
    include/animation/animation_graph.hpp
    include/animation/animation_graph_asset.hpp
    include/animation/sprite_animation.hpp
    src/animation_graph.cpp
    src/animation_graph_asset.cpp
    src/sprite_animation.cpp
)

target_link_libraries(StarAnimation PUBLIC Star::Core Star::Serialization)

if(STAR_BUILD_SKELETAL_ANIMATION)
    find_package(ozz-animation CONFIG REQUIRED)
    target_sources(StarAnimation PRIVATE include/animation/skeletal_animation.hpp src/skeletal_animation.cpp
                                         src/skeletal_archive.hpp)
    target_link_libraries(StarAnimation PRIVATE ozz::ozz_animation)
endif()
