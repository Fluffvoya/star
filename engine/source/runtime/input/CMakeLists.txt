star_add_module(Input input
    include/input/input_actions.hpp
    include/input/player_input.hpp
    src/input_actions.cpp
    src/player_input.cpp
)

target_link_libraries(StarInput PUBLIC Star::Core Star::Platform Star::Serialization)
