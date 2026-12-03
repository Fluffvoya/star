star_add_module(Input input
    include/input/player_input.hpp
    src/player_input.cpp
)

target_link_libraries(StarInput PUBLIC Star::Core Star::Platform)
