find_package(SDL3 3.2 REQUIRED CONFIG)

star_add_module(RHI rhi
    include/rhi/rhi.hpp
    include/rhi/render_graph.hpp
    include/rhi/shader_compiler.hpp
    include/rhi/vulkan.hpp
    src/null_device.cpp
    src/render_graph.cpp
    src/shader_compiler.cpp
    src/device_selection.cpp
    src/vulkan_device.cpp
    src/vulkan_probe.cpp
)

target_link_libraries(StarRHI PUBLIC Star::Core PRIVATE SDL3::SDL3)

if(STAR_BUILD_D3D12)
    if(MINGW)
        find_library(D3D12_LIB NAMES d3d12 HINTS ${CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES} REQUIRED)
    endif()
    find_package(directx-headers CONFIG REQUIRED)
    find_package(directx12-agility CONFIG REQUIRED)
    find_package(D3D12MemoryAllocator CONFIG REQUIRED)
    set_target_properties(Microsoft::DirectX12-Core Microsoft::DirectX12-Layers GPUOpen::D3D12MemoryAllocator
        PROPERTIES MAP_IMPORTED_CONFIG_DEVELOPMENT Release MAP_IMPORTED_CONFIG_PROFILE Release
                   MAP_IMPORTED_CONFIG_SHIPPING Release)

    add_library(StarD3D12Runtime STATIC src/d3d12_runtime.cpp)
    target_include_directories(StarD3D12Runtime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(StarD3D12Runtime PUBLIC Microsoft::DirectX-Headers GPUOpen::D3D12MemoryAllocator
        PRIVATE Microsoft::DirectX-Guids d3d12 dxgi)

    function(star_deploy_d3d12 target)
        add_custom_command(TARGET "${target}" POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>/D3D12"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:Microsoft::DirectX12-Core>"
                "$<TARGET_FILE:Microsoft::DirectX12-Layers>"
                "$<TARGET_FILE_DIR:${target}>/D3D12"
            VERBATIM)
        get_target_property(d3d12ma_type GPUOpen::D3D12MemoryAllocator TYPE)
        if(d3d12ma_type STREQUAL "SHARED_LIBRARY")
            add_custom_command(TARGET "${target}" POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:GPUOpen::D3D12MemoryAllocator>" "$<TARGET_FILE_DIR:${target}>"
                VERBATIM)
        endif()
    endfunction()

    if(STAR_BUILD_TESTS AND BUILD_TESTING)
        add_executable(StarD3D12DeviceSmoke EXCLUDE_FROM_ALL tests/d3d12_device_smoke.cpp)
        target_link_libraries(StarD3D12DeviceSmoke PRIVATE StarD3D12Runtime Microsoft::DirectX-Guids)
        set_target_properties(StarD3D12DeviceSmoke PROPERTIES OUTPUT_NAME star-d3d12-device-smoke)
        star_deploy_d3d12(StarD3D12DeviceSmoke)
    endif()
endif()

if(WIN32 OR (UNIX AND NOT APPLE))
    find_package(VulkanHeaders 1.3 QUIET CONFIG)
    # volk's CMake package version is the Vulkan header revision.
    find_package(volk 350 QUIET CONFIG)
    find_package(VulkanMemoryAllocator QUIET CONFIG)
    if(NOT TARGET GPUOpen::VulkanMemoryAllocator)
        find_package(unofficial-vulkan-memory-allocator QUIET CONFIG)
    endif()
    if(TARGET GPUOpen::VulkanMemoryAllocator)
        set(vma_target GPUOpen::VulkanMemoryAllocator)
    elseif(TARGET unofficial::VulkanMemoryAllocator::VulkanMemoryAllocator)
        set(vma_target unofficial::VulkanMemoryAllocator::VulkanMemoryAllocator)
    endif()

    if(TARGET Vulkan::Headers AND TARGET volk::volk AND vma_target)
        add_library(StarVulkanRuntime STATIC src/vulkan_runtime.cpp src/vma.cpp)
        target_link_libraries(StarVulkanRuntime PUBLIC Vulkan::Headers volk::volk ${vma_target}
            PRIVATE SDL3::SDL3 Star::Core)
        target_include_directories(StarVulkanRuntime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_include_directories(StarVulkanRuntime PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_BINARY_DIR}/generated/rhi")
        target_compile_definitions(StarVulkanRuntime PUBLIC VK_NO_PROTOTYPES VMA_STATIC_VULKAN_FUNCTIONS=0
            VMA_DYNAMIC_VULKAN_FUNCTIONS=1 VMA_VULKAN_VERSION=1003000)
        set_target_properties(StarVulkanRuntime PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
        target_compile_definitions(StarRHI PRIVATE STAR_WITH_VULKAN=1)
        target_link_libraries(StarRHI PRIVATE StarVulkanRuntime)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT STAR_MONOLITHIC)
            target_link_options(StarRHI PRIVATE "LINKER:--exclude-libs,libvolk.a")
        endif()
    else()
        message(STATUS "Star: Vulkan device requires Vulkan-Headers, volk 1.4.350 or newer and Vulkan Memory Allocator")
    endif()
endif()
