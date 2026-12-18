star_add_module(RHI rhi
    include/rhi/rhi.hpp
    include/rhi/d3d12.hpp
    include/rhi/metal.hpp
    include/rhi/render_graph.hpp
    include/rhi/shader_compiler.hpp
    include/rhi/vulkan.hpp
    src/null_device.cpp
    src/render_graph.cpp
    src/shader_compiler.cpp
    src/device_selection.cpp
    src/d3d12_device.cpp
    src/d3d11_device.cpp
    include/rhi/d3d11.hpp
    src/metal_device.cpp
    src/presentation_device.hpp
    src/vulkan_device.cpp
    src/vulkan_probe.cpp
)

target_link_libraries(StarRHI PUBLIC Star::Core PRIVATE SDL3::SDL3)
if(WIN32)
    target_compile_definitions(StarRHI PRIVATE NOMINMAX)
    target_link_libraries(StarRHI PRIVATE d3d11 dxgi d3dcompiler dxguid)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(metal_cpp_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../third-party/metal-cpp")
    if(NOT EXISTS "${metal_cpp_dir}/Metal/Metal.hpp")
        message(FATAL_ERROR "Initialize the pinned metal-cpp dependency with git submodule update --init --recursive.")
    endif()
    enable_language(OBJCXX)
    find_library(star_metal_framework Metal REQUIRED)
    find_library(star_foundation_framework Foundation REQUIRED)
    find_library(star_quartz_core_framework QuartzCore REQUIRED)
    target_sources(StarRHI PRIVATE src/metal_surface.hpp src/metal_surface.mm)
    target_include_directories(StarRHI PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    target_include_directories(StarRHI SYSTEM PRIVATE "${metal_cpp_dir}")
    target_compile_definitions(StarRHI PRIVATE STAR_WITH_METAL=1)
    target_link_libraries(StarRHI PRIVATE
        "${star_metal_framework}" "${star_foundation_framework}" "${star_quartz_core_framework}")
endif()

if(STAR_BUILD_D3D12)
    set_target_properties(Microsoft::DirectX12-Core Microsoft::DirectX12-Layers GPUOpen::D3D12MemoryAllocator
        PROPERTIES MAP_IMPORTED_CONFIG_DEVELOPMENT Release MAP_IMPORTED_CONFIG_PROFILE Release
                   MAP_IMPORTED_CONFIG_SHIPPING Release)

    add_library(StarD3D12Runtime STATIC src/d3d12_runtime.cpp)
    target_include_directories(StarD3D12Runtime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(StarD3D12Runtime PUBLIC Microsoft::DirectX-Headers GPUOpen::D3D12MemoryAllocator
        PRIVATE Microsoft::DirectX-Guids d3d12 dxgi)
    target_link_libraries(StarRHI PRIVATE StarD3D12Runtime Microsoft::DirectX-Guids d3d12)
    target_compile_definitions(StarRHI PRIVATE STAR_WITH_D3D12=1)

    set(d3d12_output_dir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
    if(is_multi_config)
        string(APPEND d3d12_output_dir "/$<CONFIG>")
    endif()
    set(agility_files "$<TARGET_FILE:Microsoft::DirectX12-Core>")
    if(NOT STAR_SHIPPING_DEPS)
        list(APPEND agility_files "$<TARGET_FILE:Microsoft::DirectX12-Layers>")
    endif()
    add_custom_command(TARGET StarRHI POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${d3d12_output_dir}/D3D12"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            ${agility_files}
            "${d3d12_output_dir}/D3D12"
        VERBATIM)
    get_target_property(d3d12ma_type GPUOpen::D3D12MemoryAllocator TYPE)
    if(d3d12ma_type STREQUAL "SHARED_LIBRARY")
        add_custom_command(TARGET StarRHI POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:GPUOpen::D3D12MemoryAllocator>" "${d3d12_output_dir}"
            VERBATIM)
    endif()

    if(STAR_BUILD_TESTS AND BUILD_TESTING)
        add_executable(StarD3D12DeviceSmoke tests/d3d12_device_smoke.cpp)
        if(NOT STAR_TEST_D3D12)
            set_target_properties(StarD3D12DeviceSmoke PROPERTIES EXCLUDE_FROM_ALL YES)
        endif()
        target_link_libraries(StarD3D12DeviceSmoke PRIVATE StarD3D12Runtime Microsoft::DirectX-Guids)
        set_target_properties(StarD3D12DeviceSmoke PROPERTIES OUTPUT_NAME star-d3d12-device-smoke)
        add_dependencies(StarD3D12DeviceSmoke StarRHI)
    endif()
endif()

if(NOT STAR_VULKAN STREQUAL "OFF" AND (WIN32 OR (UNIX AND NOT APPLE)))
    find_package(VulkanHeaders 1.3 QUIET CONFIG)
    if(STAR_SHIPPING_DEPS AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Use the packaged headers and let volk load the host driver at runtime.
        set(VOLK_PULL_IN_VULKAN OFF)
    endif()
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
    elseif(STAR_VULKAN STREQUAL "ON")
        message(FATAL_ERROR "Requested Vulkan needs Vulkan-Headers, volk and VMA")
    else()
        message(STATUS "Star: Vulkan device requires Vulkan-Headers, volk 1.4.350 or newer and Vulkan Memory Allocator")
    endif()
endif()
