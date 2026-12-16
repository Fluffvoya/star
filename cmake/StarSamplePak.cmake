function(star_sample_pak target)
    if(STAR_PORTABLE_SAMPLES)
        target_compile_definitions(${target} PRIVATE STAR_PORTABLE_SAMPLES=1)
    endif()
    if(NOT TARGET StarSamplePack)
        add_executable(StarSamplePack "${PROJECT_SOURCE_DIR}/samples/sample_pack.cpp")
        target_link_libraries(StarSamplePack PRIVATE Star::Asset Star::Platform Star::Input Star::Animation)
        target_compile_definitions(StarSamplePack PRIVATE STAR_SAMPLE_VERSION="${PROJECT_VERSION}")
        set_target_properties(StarSamplePack PROPERTIES OUTPUT_NAME star-sample-pack)
    endif()
    set(arguments ${ARGN})
    set(dependencies)
    set(files ${arguments})
    while(files)
        list(POP_FRONT files name path)
        list(APPEND dependencies "${path}")
    endwhile()
    get_target_property(package_name ${target} OUTPUT_NAME)
    set(pak "${CMAKE_CURRENT_BINARY_DIR}/${package_name}.pak")
    add_custom_command(OUTPUT "${pak}"
        COMMAND StarSamplePack "${pak}" ${arguments}
        DEPENDS StarSamplePack ${dependencies}
        VERBATIM)
    add_custom_target(${target}Pak DEPENDS "${pak}")
    add_dependencies(${target} ${target}Pak)
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${pak}")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>/Content"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${pak}" "$<TARGET_FILE_DIR:${target}>/Content"
        VERBATIM)
    if(APPLE)
        set_target_properties(${target} PROPERTIES INSTALL_RPATH "@executable_path/../Frameworks"
            BUILD_WITH_INSTALL_RPATH "${STAR_MONOLITHIC}")
    elseif(UNIX)
        set_target_properties(${target} PROPERTIES INSTALL_RPATH "$ORIGIN/lib"
            BUILD_WITH_INSTALL_RPATH "${STAR_MONOLITHIC}")
    endif()
    if(STAR_MONOLITHIC)
        set(package_options)
        if(WIN32)
            set(packager PackageWindowsGame.cmake)
            set(STAR_SAMPLE_SIGNTOOL "" CACHE FILEPATH "Windows SDK signtool executable")
            set(STAR_SAMPLE_SIGNING_THUMBPRINT "" CACHE STRING "Windows signing certificate thumbprint")
            set(STAR_SAMPLE_TIMESTAMP_URL "" CACHE STRING "RFC 3161 timestamp server")
            set(package_options signtool signing_thumbprint timestamp_url)
            if(NOT STAR_SAMPLE_SIGNING_THUMBPRINT STREQUAL "" AND STAR_SAMPLE_SIGNTOOL STREQUAL "")
                message(FATAL_ERROR "Sample signing requires STAR_SAMPLE_SIGNTOOL")
            endif()
            if(STAR_SAMPLE_SIGNING_THUMBPRINT STREQUAL "" AND
               (NOT STAR_SAMPLE_SIGNTOOL STREQUAL "" OR NOT STAR_SAMPLE_TIMESTAMP_URL STREQUAL ""))
                message(FATAL_ERROR "Sample signing requires STAR_SAMPLE_SIGNING_THUMBPRINT")
            endif()
        else()
            set(packager PackageUnixGame.cmake)
            if(APPLE)
                set(STAR_SAMPLE_SIGNING_IDENTITY "" CACHE STRING "Developer ID Application identity")
                set(STAR_SAMPLE_NOTARY_PROFILE "" CACHE STRING "notarytool keychain profile name")
                set(package_options signing_identity notary_profile)
                if(NOT STAR_SAMPLE_NOTARY_PROFILE STREQUAL "" AND STAR_SAMPLE_SIGNING_IDENTITY STREQUAL "")
                    message(FATAL_ERROR "Sample notarization requires STAR_SAMPLE_SIGNING_IDENTITY")
                endif()
            endif()
        endif()
        set(package_args)
        foreach(option IN LISTS package_options)
            string(TOUPPER "STAR_SAMPLE_${option}" variable)
            if(NOT "${${variable}}" STREQUAL "")
                list(APPEND package_args "-D${option}=${${variable}}")
            endif()
        endforeach()
        set(STAR_SAMPLE_RUNTIME_DIRS "" CACHE STRING "Extra runtime search directories for release samples")
        set(STAR_SAMPLE_LICENSE_FILES "" CACHE STRING "Third-party sample licenses as Name=path entries")
        set(STAR_SAMPLE_PACKAGE_DIR "${CMAKE_BINARY_DIR}/packages" CACHE PATH "Sample release directory")
        add_custom_target(${target}Package
            COMMAND "${CMAKE_COMMAND}" "-Dlauncher=$<TARGET_FILE:${target}>" "-Dpak=${pak}"
                "-Doutput_dir=${STAR_SAMPLE_PACKAGE_DIR}" "-Dgame_name=${package_name}"
                "-Dgame_version=${PROJECT_VERSION}" "-Dstar_license=${PROJECT_SOURCE_DIR}/LICENSE"
                "-Druntime_dirs=${STAR_SAMPLE_RUNTIME_DIRS}" "-Dlicense_files=${STAR_SAMPLE_LICENSE_FILES}"
                "-Dsample_config=$<CONFIG>" ${package_args} -P "${PROJECT_SOURCE_DIR}/cmake/${packager}"
            DEPENDS ${target} ${target}Pak
            VERBATIM)
    endif()
endfunction()
