if(CMAKE_GENERATOR MATCHES "^Ninja")
    set(star_test_ninja "${CMAKE_MAKE_PROGRAM}")
else()
    find_program(star_test_ninja NAMES ninja ninja-build REQUIRED)
endif()

add_custom_target(StarPublicHeadersCheck)

foreach(module IN ITEMS Core Reflection Serialization Scene RHI Jobs Platform Input Audio Physics Asset Animation AssetPipeline Renderer EditorCore EditorUI UI)
    if(NOT TARGET Star${module})
        continue()
    endif()
    get_target_property(module_output Star${module} OUTPUT_NAME)
    string(REGEX REPLACE "^star-" "" module_slug "${module_output}")
    set(target "Star${module}Tests")
    set(test_name "${module_slug}-tests")

    get_target_property(module_source_dir Star${module} SOURCE_DIR)
    if(module STREQUAL "AssetPipeline")
        set(test_source "${module_source_dir}/tests/asset_database_tests.cpp")
        list(APPEND test_source "${module_source_dir}/tests/derived_data_cache_tests.cpp")
        list(APPEND test_source "${module_source_dir}/tests/texture_importer_tests.cpp")
        list(APPEND test_source "${module_source_dir}/tests/model_importer_tests.cpp")
        list(APPEND test_source "${module_source_dir}/tests/audio_importer_tests.cpp")
        list(APPEND test_source "${module_source_dir}/tests/sprite_atlas_importer_tests.cpp")
        list(APPEND test_source "${module_source_dir}/tests/convex_decomposition_tests.cpp")
    elseif(module STREQUAL "EditorUI")
        set(test_source "${module_source_dir}/tests/editor_ui_tests.cpp"
            "${module_source_dir}/tests/build_diagnostic_tests.cpp"
            "${module_source_dir}/src/build_diagnostic.cpp")
    elseif(module MATCHES "^(Serialization|Scene|Input|Audio|Physics|Asset|Animation|Renderer|EditorCore|UI)$")
        set(test_source "${module_source_dir}/tests/${module_slug}_tests.cpp")
    else()
        set(test_source "${module_slug}_tests.cpp")
    endif()
    add_executable(${target} ${test_source} test_main.cpp)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${target} PRIVATE Star::${module})
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "star-${test_name}")

    add_test(NAME ${test_name} COMMAND ${target})

    set(include_dir "${module_source_dir}/include")
    file(GLOB_RECURSE public_headers RELATIVE "${include_dir}" CONFIGURE_DEPENDS
        "${include_dir}/*.h" "${include_dir}/*.hpp")
    list(APPEND public_headers "${module_slug}/export.hpp")

    set(header_target "Star${module}PublicHeadersCheck")
    add_library(${header_target} OBJECT EXCLUDE_FROM_ALL)
    target_link_libraries(${header_target} PRIVATE Star::${module})
    set_target_properties(${header_target} PROPERTIES
        DISABLE_PRECOMPILE_HEADERS ON
        UNITY_BUILD OFF
    )
    foreach(header IN LISTS public_headers)
        set(check_source "${CMAKE_CURRENT_BINARY_DIR}/public-headers/${module_slug}/${header}.cpp")
        file(GENERATE OUTPUT "${check_source}" CONTENT "#include \"${header}\"\n")
        target_sources(${header_target} PRIVATE "${check_source}")
    endforeach()
    add_dependencies(StarPublicHeadersCheck ${header_target})
endforeach()

add_test(NAME public-headers COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
    --target StarPublicHeadersCheck --config "$<CONFIG>")

if(TARGET StarHeaderTool)
    add_executable(StarGeneratedReflectionTests generated_reflection_tests.cpp test_main.cpp)
    target_link_libraries(StarGeneratedReflectionTests PRIVATE Star::Serialization)
    set_target_properties(StarGeneratedReflectionTests PROPERTIES OUTPUT_NAME star-generated-reflection-tests)
    star_generate_reflection(StarGeneratedReflectionTests generated_tests 37
        HEADERS fixtures/reflected_types.hpp
        INCLUDE_DIRS "${PROJECT_SOURCE_DIR}/engine/source/runtime/reflection/include")
    add_test(NAME generated-reflection COMMAND StarGeneratedReflectionTests)
    add_test(NAME generated-reflection-incremental
        COMMAND "${CMAKE_COMMAND}"
            "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/generated-reflection-incremental"
            "-Dtool=$<TARGET_FILE:StarHeaderTool>"
            "-Droot=${PROJECT_SOURCE_DIR}"
            "-Dcompiler=${CMAKE_CXX_COMPILER}"
            "-Dninja=${star_test_ninja}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/generated_reflection_incremental.cmake")
endif()

target_sources(StarAssetTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/runtime/asset/tests/material_tests.cpp")
target_sources(StarAssetTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/runtime/asset/tests/pak_tests.cpp")
if(STAR_BUILD_SKELETAL_ANIMATION AND TARGET StarAssetPipeline)
    target_sources(StarAnimationTests PRIVATE
        "${PROJECT_SOURCE_DIR}/engine/source/runtime/animation/tests/skeletal_animation_tests.cpp")
    target_link_libraries(StarAnimationTests PRIVATE Star::AssetPipeline)
    target_sources(StarAssetPipelineTests PRIVATE
        "${PROJECT_SOURCE_DIR}/engine/source/editor/asset-pipeline/tests/skinned_model_importer_tests.cpp")
    target_link_libraries(StarAssetPipelineTests PRIVATE Star::Animation)
    target_sources(StarSceneTests PRIVATE
        "${PROJECT_SOURCE_DIR}/engine/source/runtime/scene/tests/scene_animation_tests.cpp")
    target_link_libraries(StarSceneTests PRIVATE Star::AssetPipeline)
endif()
if(TARGET StarUITests)
    target_sources(StarUITests PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/runtime/ui/tests/ui_text_tests.cpp")
    target_compile_definitions(StarUITests PRIVATE
        "STAR_UI_TEST_FONT=\"${PROJECT_SOURCE_DIR}/engine/source/third-party/imgui/misc/fonts/DroidSans.ttf\"")
endif()
target_sources(StarAssetTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/runtime/asset/tests/sprite_atlas_tests.cpp")
target_sources(StarRendererTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/runtime/renderer/tests/sprite_tests.cpp")
target_sources(StarRendererTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/runtime/renderer/tests/camera_2d_tests.cpp")
target_sources(StarRendererTests PRIVATE "${PROJECT_SOURCE_DIR}/engine/source/runtime/renderer/tests/sprite_atlas_tests.cpp")

if(WIN32)
    option(STAR_TEST_VULKAN_APPLICATIONS "Test Windows application presentation on Vulkan without validation layers" OFF)
    set(check_vulkan OFF)
    if(STAR_TEST_VULKAN_APPLICATIONS OR STAR_TEST_WINDOWS_VULKAN)
        set(check_vulkan ON)
    endif()
    foreach(app IN ITEMS StarEditor StarPlatformer StarPushBoxes)
        if(TARGET ${app} AND (app STREQUAL "StarEditor" OR NOT STAR_PORTABLE_SAMPLES))
            get_target_property(app_name ${app} OUTPUT_NAME)
            add_test(NAME ${app_name}-d3d11 COMMAND "${CMAKE_COMMAND}"
                "-Dapplication=$<TARGET_FILE:${app}>" "-Dcheck_vulkan=${check_vulkan}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/d3d11_application.cmake")
            set_tests_properties(${app_name}-d3d11 PROPERTIES TIMEOUT 300 LABELS "d3d11" RUN_SERIAL TRUE)
            foreach(backend IN ITEMS d3d12 vulkan)
                if((backend STREQUAL "d3d12" AND STAR_TEST_D3D12) OR (backend STREQUAL "vulkan" AND check_vulkan))
                    add_test(NAME ${app_name}-${backend} COMMAND "${CMAKE_COMMAND}"
                        "-Dapplication=$<TARGET_FILE:${app}>" "-Dbackend=${backend}"
                        -P "${CMAKE_CURRENT_SOURCE_DIR}/modern_application.cmake")
                    set_tests_properties(${app_name}-${backend} PROPERTIES
                        TIMEOUT 100 LABELS "${backend}" RUN_SERIAL TRUE)
                endif()
            endforeach()
        endif()
    endforeach()
endif()

if(TARGET StarPlatformer)
    add_test(NAME platformer-verify COMMAND StarPlatformer --verify)
    set_tests_properties(platformer-verify PROPERTIES TIMEOUT 30)
endif()
if(TARGET StarTool)
    if(WIN32)
        set(star_cook_test_platform windows)
    elseif(APPLE)
        set(star_cook_test_platform macos)
    else()
        set(star_cook_test_platform linux)
    endif()
    add_test(NAME cook-project-cli COMMAND "${CMAKE_COMMAND}"
        "-Dtool=$<TARGET_FILE:StarTool>" "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/cook-cli"
        "-Dplatform=${star_cook_test_platform}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cook_project_cli.cmake")
    if(NOT STAR_MONOLITHIC)
        add_test(NAME native-project-cli COMMAND "${CMAKE_COMMAND}"
            "-Dtool=$<TARGET_FILE:StarTool>" "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/native-project"
            "-Dplatform=${star_cook_test_platform}" "-Dsuffix=${CMAKE_SHARED_MODULE_SUFFIX}"
            "-Dcompiler=${CMAKE_CXX_COMPILER}" "-Dninja=${star_test_ninja}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/native_project_cli.cmake")
        set_tests_properties(native-project-cli PROPERTIES TIMEOUT 240)
    endif()
    if(TARGET StarUI)
        add_test(NAME cook-input-ui COMMAND "${CMAKE_COMMAND}"
            "-Dtool=$<TARGET_FILE:StarTool>" "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/cook-cli"
            "-Dplatform=${star_cook_test_platform}" "-Dsource=${PROJECT_SOURCE_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cook_input_ui.cmake")
    endif()
    if(STAR_TEST_D3D12 AND STAR_COOK_D3D12 AND TARGET StarGame)
        add_test(NAME d3d12-packaged-scene COMMAND "${CMAKE_COMMAND}"
            "-Dtool=$<TARGET_FILE:StarTool>" "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/native-game"
            "-Dlauncher=$<TARGET_FILE:StarGame>" -P "${CMAKE_CURRENT_SOURCE_DIR}/native_game.cmake")
        set_tests_properties(d3d12-packaged-scene PROPERTIES LABELS "d3d12" TIMEOUT 90)
    endif()
    if(TARGET StarGameCrashTest AND WIN32)
        add_test(NAME windows-game-settings COMMAND "${CMAKE_COMMAND}"
            "-Dtool=$<TARGET_FILE:StarTool>" "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/cook-cli"
            "-Dplatform=windows" "-Dlauncher=$<TARGET_FILE:StarGame>" "-Dtest_console=${STAR_GAME_CONSOLE}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cook_project_cli.cmake")
        add_test(NAME windows-game-crash-dump COMMAND "${CMAKE_COMMAND}"
            "-Dtool=$<TARGET_FILE:StarTool>" "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/cook-cli"
            "-Dplatform=windows" "-Dcrash_launcher=$<TARGET_FILE:StarGameCrashTest>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cook_project_cli.cmake")
        set_tests_properties(windows-game-crash-dump PROPERTIES TIMEOUT 30)
        if(NOT STAR_MONOLITHIC)
            # These fixtures copy the launcher out of the development DLL directory.
            set_tests_properties(windows-game-settings windows-game-crash-dump PROPERTIES
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:StarGame>")
        endif()
    elseif(TARGET StarGameCrashTest AND UNIX)
        add_test(NAME unix-game-crash-report COMMAND "${CMAKE_COMMAND}"
            "-Dtool=$<TARGET_FILE:StarTool>" "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/cook-cli"
            "-Dplatform=${star_cook_test_platform}" "-Dcrash_launcher=$<TARGET_FILE:StarGameCrashTest>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cook_project_cli.cmake")
        set_tests_properties(unix-game-crash-report PROPERTIES TIMEOUT 30)
    endif()
endif()
if(TARGET StarSignalRun)
    add_test(NAME signal-run-verify COMMAND StarSignalRun --verify)
    set_tests_properties(signal-run-verify PROPERTIES TIMEOUT 30)
endif()

if(TARGET StarPushBoxes)
    add_test(NAME push-boxes-verify COMMAND StarPushBoxes --verify)
    set_tests_properties(push-boxes-verify PROPERTIES TIMEOUT 30)
endif()

if(TARGET StarSpriteShaders)
    get_target_property(sprite_shaders StarSpriteShaders STAR_SPRITE_SPIRV)
    add_executable(StarSpriteVulkanSmoke sprite_vulkan_smoke.cpp)
    add_dependencies(StarSpriteVulkanSmoke StarSpriteShaders)
    target_link_libraries(StarSpriteVulkanSmoke PRIVATE Star::Renderer)
    set_target_properties(StarSpriteVulkanSmoke PROPERTIES OUTPUT_NAME star-sprite-vulkan-smoke)
    if(WIN32)
        get_target_property(sprite_dxbc StarSpriteShaders STAR_SPRITE_DXBC)
        add_test(NAME sprite-d3d11 COMMAND StarSpriteVulkanSmoke ${sprite_dxbc} --d3d11)
        set_tests_properties(sprite-d3d11 PROPERTIES TIMEOUT 30)
        if(STAR_TEST_D3D12)
            add_test(NAME sprite-d3d12 COMMAND StarSpriteVulkanSmoke ${sprite_dxbc} --d3d12)
            set_tests_properties(sprite-d3d12 PROPERTIES LABELS "d3d12" TIMEOUT 60)
        endif()
    endif()
    add_test(NAME sprite-vulkan COMMAND StarSpriteVulkanSmoke ${sprite_shaders})
    set_tests_properties(sprite-vulkan PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
endif()

find_package(Threads REQUIRED)
find_package(SDL3 3.2 REQUIRED CONFIG)
target_sources(StarCoreTests PRIVATE config_tests.cpp containers_tests.cpp cvar_tests.cpp delegate_tests.cpp global_allocator_tests.cpp math_tests.cpp small_vector_tests.cpp)
target_sources(StarCoreTests PRIVATE spsc_queue_tests.cpp)
if(STAR_MIMALLOC_AVAILABLE)
    target_compile_definitions(StarCoreTests PRIVATE STAR_WITH_MIMALLOC=1)
endif()
target_link_libraries(StarCoreTests PRIVATE Threads::Threads)
target_sources(StarJobsTests PRIVATE task_graph_tests.cpp)
add_executable(StarJobsWorkerCountTests jobs_worker_count_tests.cpp test_main.cpp)
target_link_libraries(StarJobsWorkerCountTests PRIVATE Star::Jobs)
set_target_properties(StarJobsWorkerCountTests PROPERTIES OUTPUT_NAME "star-jobs-worker-count-tests")
add_test(NAME jobs-worker-count COMMAND StarJobsWorkerCountTests)
set_tests_properties(jobs-worker-count PROPERTIES ENVIRONMENT "STAR_JOBS_WORKERS=2")
target_sources(StarPlatformTests PRIVATE platform_thread_tests.cpp)
target_link_libraries(StarPlatformTests PRIVATE Threads::Threads SDL3::SDL3)

add_library(StarPlatformTestModule MODULE platform_test_module.cpp)
set_target_properties(StarPlatformTestModule PROPERTIES OUTPUT_NAME star-platform-test-module)
add_dependencies(StarPlatformTests StarPlatformTestModule)
target_compile_definitions(StarPlatformTests PRIVATE STAR_PLATFORM_TEST_MODULE="$<TARGET_FILE_NAME:StarPlatformTestModule>")
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:StarPlatformTestModule>/star-platform-map.txt"
    CONTENT "Star mapping\n" NEWLINE_STYLE UNIX)
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:StarPlatformTestModule>/star-platform-map-empty.txt" CONTENT "")

set_tests_properties(jobs-tests jobs-worker-count platform-tests PROPERTIES TIMEOUT 30)
if(TARGET StarPhysics)
    set_tests_properties(physics-tests PROPERTIES TIMEOUT 30)
    target_compile_definitions(StarSceneTests PRIVATE STAR_TEST_SCENE_PHYSICS=1)
    if(TARGET StarAssetPipelineTests AND STAR_BUILD_COACD)
        target_compile_definitions(StarAssetPipelineTests PRIVATE STAR_TEST_COACD_PHYSICS=1)
        target_link_libraries(StarAssetPipelineTests PRIVATE Star::Physics)
    endif()
endif()
set_tests_properties(platform-tests PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1"
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:StarPlatformTestModule>"
)

if(STAR_TEST_WINDOWS_VULKAN)
    if(NOT TARGET StarVulkanMesh OR NOT STAR_SPIRV_VAL)
        message(FATAL_ERROR "Windows Vulkan acceptance requires the Vulkan mesh sample, slangc and spirv-val")
    endif()

    add_test(NAME windows-vulkan-rhi COMMAND StarRHITests)
    add_test(NAME windows-vulkan-present COMMAND StarVulkanMesh --validation --frames=12)
    set(vulkan_tests windows-vulkan-rhi windows-vulkan-present)
    set(sync_validation "VK_LAYER_VALIDATE_SYNC=1")
    if(TARGET StarVulkanForward)
        add_test(NAME windows-vulkan-forward COMMAND StarVulkanForward
            "$<TARGET_FILE_DIR:StarVulkanForward>/forward-scene.obj"
            "${CMAKE_CURRENT_BINARY_DIR}/windows-vulkan-forward.ppm" 3)
        list(APPEND vulkan_tests windows-vulkan-forward)
    endif()
    set_tests_properties(${vulkan_tests} PROPERTIES
        LABELS "windows-vulkan"
        TIMEOUT 60
        ENVIRONMENT "${sync_validation}"
        FAIL_REGULAR_EXPRESSION "[[]error[]] Vulkan:;Validation Error:"
    )
    set_property(TEST windows-vulkan-rhi APPEND PROPERTY ENVIRONMENT
        "STAR_TEST_REQUIRE_VULKAN=1" "STAR_TEST_VULKAN_VALIDATION=1")
    set_property(TEST windows-vulkan-present APPEND PROPERTY ENVIRONMENT "SDL_VIDEODRIVER=windows")
endif()

if(STAR_TEST_D3D12)
    if(NOT TARGET StarPresentTriangle)
        message(FATAL_ERROR "D3D12 acceptance requires the present-triangle sample and slangc")
    endif()
    add_test(NAME d3d12-device COMMAND StarD3D12DeviceSmoke)
    add_test(NAME d3d12-present-triangle COMMAND StarPresentTriangle --d3d12 --frames=12)
    add_test(NAME d3d12-gpu-culling COMMAND StarPresentTriangle --d3d12 --modern --frames=12)
    set_tests_properties(d3d12-device d3d12-present-triangle d3d12-gpu-culling PROPERTIES LABELS "d3d12" TIMEOUT 60)
    set_tests_properties(d3d12-present-triangle d3d12-gpu-culling PROPERTIES FAIL_REGULAR_EXPRESSION "\\[error\\]")
endif()

if(STAR_TEST_METAL)
    if(NOT TARGET StarPresentTriangle)
        message(FATAL_ERROR "Metal acceptance requires the present-triangle sample and slangc")
    endif()
    add_test(NAME metal-rhi COMMAND StarRHITests)
    add_test(NAME metal-present-triangle COMMAND StarPresentTriangle --metal --frames=12)
    add_test(NAME metal-modern-triangle COMMAND StarPresentTriangle --metal --modern --frames=12)
    set_tests_properties(metal-rhi metal-present-triangle metal-modern-triangle PROPERTIES LABELS "metal" TIMEOUT 60)
    set_tests_properties(metal-rhi PROPERTIES ENVIRONMENT "STAR_TEST_REQUIRE_METAL=1")
    set_tests_properties(metal-present-triangle metal-modern-triangle PROPERTIES FAIL_REGULAR_EXPRESSION "\\[error\\]")
endif()


if(STAR_TEST_VULKAN)
    if(NOT TARGET StarSceneForward)
        message(FATAL_ERROR "Vulkan smoke tests require the scene forward sample and its shaders")
    endif()
    add_test(NAME vulkan-scene-forward COMMAND StarSceneForward
        "${CMAKE_CURRENT_BINARY_DIR}/vulkan-scene-forward.ppm" 4)
    set_tests_properties(vulkan-scene-forward PROPERTIES
        LABELS "vulkan"
        SKIP_RETURN_CODE 77
        TIMEOUT 180
        ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        FAIL_REGULAR_EXPRESSION "[[]error[]] Vulkan:;Validation Error:")
    if(TARGET StarTool)
        add_test(NAME vulkan-cooked-forward COMMAND "${CMAKE_COMMAND}" "-Dtool=$<TARGET_FILE:StarTool>"
            "-Dforward=$<TARGET_FILE:StarSceneForward>" "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/cook-cli"
            "-Dplatform=${star_cook_test_platform}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cook_project_cli.cmake")
        set_tests_properties(vulkan-cooked-forward PROPERTIES LABELS "vulkan" TIMEOUT 180
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" FAIL_REGULAR_EXPRESSION "[[]error[]] Vulkan:;Validation Error:")
    endif()

    if(TARGET StarPresentTriangle)
        add_test(NAME vulkan-present-triangle COMMAND StarPresentTriangle --vulkan --frames=3 --validation)
        add_test(NAME vulkan-modern-triangle COMMAND StarPresentTriangle --vulkan --modern --frames=12 --validation)
        set_tests_properties(vulkan-present-triangle vulkan-modern-triangle PROPERTIES
            LABELS "vulkan"
            TIMEOUT 60
            ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
            FAIL_REGULAR_EXPRESSION "[[]error[]] Vulkan:;Validation Error:")
        set_tests_properties(vulkan-present-triangle PROPERTIES SKIP_RETURN_CODE 77)
        set_property(TEST vulkan-modern-triangle APPEND PROPERTY FAIL_REGULAR_EXPRESSION "\\[error\\]")
    endif()
endif()

if(NOT STAR_MONOLITHIC)
    set(game_fixture_source "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/game-module")
    set(game_fixture_build "${CMAKE_CURRENT_BINARY_DIR}/game-module/$<CONFIG>")
    set(game_fixture_file "${game_fixture_build}/star-game-module${CMAKE_SHARED_MODULE_SUFFIX}")
    set(reload_fixture_file "${game_fixture_build}/star-game-module-reload${CMAKE_SHARED_MODULE_SUFFIX}")
    set(failing_fixture_file "${game_fixture_build}/star-game-module-failing${CMAKE_SHARED_MODULE_SUFFIX}")
    set(auxiliary_fixture_file "${game_fixture_build}/star-auxiliary-module${CMAKE_SHARED_MODULE_SUFFIX}")
    set(failing_auxiliary_fixture_file
        "${game_fixture_build}/star-auxiliary-module-failing${CMAKE_SHARED_MODULE_SUFFIX}")
    add_custom_command(
        OUTPUT "${game_fixture_file}" "${reload_fixture_file}" "${failing_fixture_file}"
            "${auxiliary_fixture_file}" "${failing_auxiliary_fixture_file}"
        COMMAND "${CMAKE_COMMAND}" -S "${game_fixture_source}" -B "${game_fixture_build}" -G Ninja
            "-DCMAKE_MAKE_PROGRAM=${star_test_ninja}"
            "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DCMAKE_BUILD_TYPE=$<CONFIG>"
            "-DSTAR_MODULE_SUFFIX=${CMAKE_SHARED_MODULE_SUFFIX}"
            "-DStarEngine_DIR=${CMAKE_BINARY_DIR}/sdk"
        COMMAND "${CMAKE_COMMAND}" --build "${game_fixture_build}"
        DEPENDS StarScene StarCore StarReflection StarSerialization "${CMAKE_BINARY_DIR}/sdk/StarEngineConfig.cmake"
            "${game_fixture_source}/CMakeLists.txt"
            "${game_fixture_source}/game_module_fixture.cpp"
            "${game_fixture_source}/game_module_fixture.hpp"
        VERBATIM)
    add_custom_target(StarIndependentGameModuleFixture
        DEPENDS "${game_fixture_file}" "${reload_fixture_file}" "${failing_fixture_file}"
            "${auxiliary_fixture_file}" "${failing_auxiliary_fixture_file}")
    add_executable(StarGameModuleTests game_module_tests.cpp test_main.cpp)
    target_link_libraries(StarGameModuleTests PRIVATE Star::Scene ${CMAKE_DL_LIBS})
    target_compile_definitions(StarGameModuleTests PRIVATE "STAR_GAME_MODULE_PATH=\"${game_fixture_file}\"")
    set_target_properties(StarGameModuleTests PROPERTIES OUTPUT_NAME star-game-module-tests)
    add_dependencies(StarGameModuleTests StarIndependentGameModuleFixture)
    if(TARGET StarEditorCoreTests)
        add_dependencies(StarEditorCoreTests StarIndependentGameModuleFixture)
        target_compile_definitions(StarEditorCoreTests PRIVATE
            "STAR_GAME_MODULE_PATH=\"${game_fixture_file}\""
            "STAR_RELOAD_MODULE_PATH=\"${reload_fixture_file}\""
            "STAR_FAILING_MODULE_PATH=\"${failing_fixture_file}\""
            "STAR_AUXILIARY_MODULE_PATH=\"${auxiliary_fixture_file}\""
            "STAR_FAILING_AUXILIARY_MODULE_PATH=\"${failing_auxiliary_fixture_file}\"")
        target_link_libraries(StarEditorCoreTests PRIVATE ${CMAKE_DL_LIBS})
    endif()
    if(TARGET StarEditorUITests)
        add_dependencies(StarEditorUITests StarIndependentGameModuleFixture)
        target_compile_definitions(StarEditorUITests PRIVATE
            "STAR_GAME_MODULE_PATH=\"${game_fixture_file}\""
            "STAR_FAILING_MODULE_PATH=\"${failing_fixture_file}\"")
    endif()
    add_test(NAME game-module-tests COMMAND StarGameModuleTests)
endif()

add_test(NAME dependency-audit COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/dependency_audit.cmake")
add_test(NAME package-notices COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/package_notices.cmake")
add_test(NAME dependency-presets COMMAND "${CMAKE_COMMAND}" -DSTAR_CHECK_ONLY=ON
    -P "${PROJECT_SOURCE_DIR}/tools/verify_dependency_matrix.cmake")
add_test(NAME dependency-system-packages COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/system_packages.cmake")
