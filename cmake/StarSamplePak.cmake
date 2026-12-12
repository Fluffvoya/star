function(star_sample_pak target)
    if(NOT TARGET StarSamplePack)
        add_executable(StarSamplePack "${PROJECT_SOURCE_DIR}/samples/sample_pack.cpp")
        target_link_libraries(StarSamplePack PRIVATE Star::Asset Star::Platform)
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
endfunction()
