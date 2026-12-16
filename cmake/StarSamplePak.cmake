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
        if(WIN32)
            set(packager PackageWindowsGame.cmake)
        else()
            set(packager PackageUnixGame.cmake)
        endif()
        set(STAR_SAMPLE_RUNTIME_DIRS "" CACHE STRING "Extra runtime search directories for release samples")
        set(STAR_SAMPLE_LICENSE_FILES "" CACHE STRING "Third-party sample licenses as Name=path entries")
        set(STAR_SAMPLE_PACKAGE_DIR "${CMAKE_BINARY_DIR}/packages" CACHE PATH "Sample release directory")
        add_custom_target(${target}Package
            COMMAND "${CMAKE_COMMAND}" "-Dlauncher=$<TARGET_FILE:${target}>" "-Dpak=${pak}"
                "-Doutput_dir=${STAR_SAMPLE_PACKAGE_DIR}" "-Dgame_name=${package_name}"
                "-Dgame_version=${PROJECT_VERSION}" "-Dstar_license=${PROJECT_SOURCE_DIR}/LICENSE"
                "-Druntime_dirs=${STAR_SAMPLE_RUNTIME_DIRS}" "-Dlicense_files=${STAR_SAMPLE_LICENSE_FILES}"
                "-Dsample_config=$<CONFIG>" -P "${PROJECT_SOURCE_DIR}/cmake/${packager}"
            DEPENDS ${target} ${target}Pak
            VERBATIM)
    endif()
endfunction()
