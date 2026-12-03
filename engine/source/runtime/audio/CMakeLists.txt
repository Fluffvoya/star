find_package(Threads REQUIRED)

star_add_module(Audio audio
    include/audio/audio_engine.hpp
    src/audio_engine.cpp
    src/miniaudio_impl.c
)

target_include_directories(StarAudio SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/third-party/miniaudio")
target_link_libraries(StarAudio PUBLIC Star::Core PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
set_target_properties(StarAudio PROPERTIES C_VISIBILITY_PRESET hidden)

if(UNIX)
    target_link_libraries(StarAudio PRIVATE m)
endif()
