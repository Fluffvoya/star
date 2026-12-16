function(check_basic mode)
    execute_process(COMMAND "${application}" --frames=12 ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 45)
    message(STATUS "${mode}\n${out}\n${err}")
    if(NOT status EQUAL 0 OR NOT out MATCHES "RHI=d3d11 tier=Basic" OR
        NOT "${out}${err}" MATCHES "(Presented 12 (platformer )?frames on D3D11 Basic|Editor stopped after 12 frames)")
        message(FATAL_ERROR "D3D11 Basic presentation failed in ${mode}")
    endif()
    if(mode STREQUAL "fallback" AND NOT err MATCHES "--d3d12 .*unavailable.*--vulkan .*unavailable")
        message(FATAL_ERROR "Expected failed attempts in D3D12, Vulkan order")
    endif()
endfunction()

check_basic(explicit --d3d11)
set(ENV{VK_DRIVER_FILES} "${CMAKE_CURRENT_BINARY_DIR}/missing-vulkan-driver.json")
set(ENV{VK_ICD_FILENAMES} "$ENV{VK_DRIVER_FILES}")
check_basic(fallback)
execute_process(COMMAND "${application}" --vulkan --frames=1
    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 30)
if(NOT status EQUAL 1 OR out MATCHES "RHI=" OR NOT err MATCHES "--vulkan .*unavailable")
    message(FATAL_ERROR "Explicit Vulkan request did not fail closed: ${status} ${out} ${err}")
endif()
