if(STAR_SHIPPING_DEPS)
    message(STATUS "Star: supply shipping dependencies through the configured toolchain")
endif()

find_package(SDL3 3.2 REQUIRED CONFIG)
find_package(Threads REQUIRED)

star_add_module(Platform platform
    include/platform/clock.hpp
    include/platform/dynamic_library.hpp
    include/platform/input_codes.hpp
    include/platform/mapped_file.hpp
    include/platform/platform.hpp
    include/platform/thread.hpp
    include/platform/window.hpp
    src/clock.cpp
    src/dynamic_library.cpp
    src/input_codes.cpp
    src/mapped_file.cpp
    src/platform.cpp
    src/thread.cpp
    src/window.cpp
)

target_link_libraries(StarPlatform PRIVATE SDL3::SDL3 Threads::Threads ${CMAKE_DL_LIBS})
