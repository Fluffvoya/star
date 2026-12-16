find_program(STAR_SLANGC NAMES slangc DOC "Slang shader compiler executable")
find_program(STAR_SPIRV_VAL NAMES spirv-val DOC "SPIR-V validator executable")

function(star_compile_slang output source entry stage backend)
    set(reflection "${output}.json")
    set(validation)
    if(backend STREQUAL "vulkan")
        set(target spirv)
        set(profile -profile spirv_1_6)
        if(STAR_SPIRV_VAL)
            set(validation COMMAND "${STAR_SPIRV_VAL}" --target-env vulkan1.3 "${output}")
        endif()
    elseif(backend STREQUAL "d3d11" AND WIN32)
        set(target dxbc)
        set(profile -profile sm_5_0 -DSTAR_D3D11=1)
    elseif(backend STREQUAL "d3d12")
        set(target dxil)
        set(profile -profile sm_6_6)
    elseif(backend STREQUAL "metal")
        set(target metal)
        set(profile)
    else()
        message(FATAL_ERROR "Unsupported Slang backend '${backend}' for ${source} (${entry}, ${stage})")
    endif()
    add_custom_command(
        OUTPUT "${output}"
        BYPRODUCTS "${reflection}"
        COMMAND "${CMAKE_COMMAND}" -E rm -f "${output}" "${reflection}"
        COMMAND "${STAR_SLANGC}" "${source}" -entry "${entry}" -stage "${stage}"
            -target "${target}" ${profile} ${ARGN} -o "${output}"
            -reflection-json "${reflection}" -depfile "${output}.d"
        ${validation}
        DEPENDS "${source}" "${STAR_SLANGC}"
        DEPFILE "${output}.d"
        COMMENT "Compiling ${source} (${entry}, ${stage}) for ${backend} (${target})"
        VERBATIM
    )
endfunction()

function(star_compile_slang_spirv output source entry stage)
    star_compile_slang("${output}" "${source}" "${entry}" "${stage}" vulkan ${ARGN})
endfunction()
