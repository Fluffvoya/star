star_add_module(Scene scene
    include/scene/camera_2d.hpp
    include/scene/components.hpp
    include/scene/game_object.hpp
    include/scene/game_module.hpp
    include/scene/scene.hpp
    include/scene/scene_archive.hpp
    include/scene/sprite_scene.hpp
    include/scene/sprite_snapshot.hpp
    include/scene/static_render_snapshot.hpp
    include/scene/world.hpp
    include/scene/system.hpp
    src/builtin_components.cpp
    src/scene_animation.cpp
    src/scene_animation.hpp
    src/camera_2d.cpp
    src/builtin_components.hpp
    src/game_module.cpp
    src/scene.cpp
    src/scene_archive.cpp
    src/scene_archive_access.hpp
    src/sprite_scene.cpp
    src/sprite_snapshot.cpp
    src/static_render_snapshot.cpp
    src/transform_math.cpp
    src/transform_math.hpp
    src/world.cpp
    src/world_audio.cpp
    src/world_audio.hpp
    src/system.cpp
)

target_link_libraries(StarScene PUBLIC Star::Core Star::Reflection Star::Serialization Star::Asset Star::Renderer Star::Audio PRIVATE EnTT::EnTT Star::Jobs Star::Platform Star::Animation)

if(STAR_BUILD_SKELETAL_ANIMATION)
    target_compile_definitions(StarScene PRIVATE STAR_WITH_SKELETAL_ANIMATION=1)
endif()

if(TARGET StarPhysics)
    target_sources(StarScene PRIVATE src/scene_physics_2d.cpp src/scene_physics_2d.hpp
                                     src/scene_physics_3d.cpp src/scene_physics_3d.hpp)
    target_compile_definitions(StarScene PRIVATE STAR_WITH_SCENE_PHYSICS=1)
    target_link_libraries(StarScene PRIVATE Star::Physics)
endif()
target_compile_definitions(StarScene PRIVATE $<$<CONFIG:Shipping>:STAR_SCENE_PAK_ONLY=1>)
