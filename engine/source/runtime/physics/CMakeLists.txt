find_package(box2d 3.1 CONFIG REQUIRED)
find_package(Jolt CONFIG REQUIRED)
set_target_properties(Jolt::Jolt PROPERTIES
    MAP_IMPORTED_CONFIG_DEVELOPMENT Release
    MAP_IMPORTED_CONFIG_PROFILE Release
    MAP_IMPORTED_CONFIG_SHIPPING Release
)

star_add_module(Physics physics
    include/physics/physics_scene_2d.hpp
    include/physics/physics_scene_3d.hpp
    src/physics_scene_2d.cpp
    src/physics_scene_3d.cpp
)

target_link_libraries(StarPhysics PUBLIC Star::Core PRIVATE Star::Jobs box2d::box2d Jolt::Jolt)

# The pinned Jolt package builds its polymorphic classes without C++ RTTI.
if(MSVC)
    set_source_files_properties(src/physics_scene_3d.cpp PROPERTIES COMPILE_OPTIONS /GR-)
else()
    set_source_files_properties(src/physics_scene_3d.cpp PROPERTIES COMPILE_OPTIONS -fno-rtti)
endif()
