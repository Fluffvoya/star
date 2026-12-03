find_package(box2d 3.1 CONFIG REQUIRED)

star_add_module(Physics physics
    include/physics/physics_scene_2d.hpp
    src/physics_scene_2d.cpp
)

target_link_libraries(StarPhysics PUBLIC Star::Core PRIVATE Star::Jobs box2d::box2d)
