star_add_module(Animation animation
    include/animation/sprite_animation.hpp
    src/sprite_animation.cpp
)

target_link_libraries(StarAnimation PUBLIC Star::Core Star::Serialization)
