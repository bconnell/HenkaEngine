include("${CMAKE_CURRENT_LIST_DIR}/../examples/sandbox3d/route_exhaust_sources.cmake")

# Release test binaries must keep their assertions active. The engine and
# application targets retain the normal NDEBUG optimization contract, but a
# test binary that compiles out its checks can hide both regressions and
# warning-as-error failures in assertion-only code paths. Force the undefine
# through a header so MSVC does not emit D9025 for conflicting command-line
# definitions.
if(MSVC)
    add_compile_options("/FI${CMAKE_CURRENT_SOURCE_DIR}/test_assertions.h")
else()
    add_compile_options("-include${CMAKE_CURRENT_SOURCE_DIR}/test_assertions.h")
endif()

add_executable(henka_sha256_tests test_sha256.c)
target_link_libraries(henka_sha256_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sha256_tests)
add_test(NAME henka_sha256_tests COMMAND henka_sha256_tests)

add_executable(henka_frame_capture_bmp_tests test_frame_capture_bmp.c)
target_link_libraries(henka_frame_capture_bmp_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_frame_capture_bmp_tests)
add_test(NAME henka_frame_capture_bmp_tests COMMAND henka_frame_capture_bmp_tests
    "${CMAKE_CURRENT_BINARY_DIR}/native-frame-provenance-test.bmp")

add_executable(henka_sandbox3d_foosball_rules_tests
    ../examples/sandbox3d/foosball_rules.c
    test_sandbox3d_foosball_rules.c)
target_link_libraries(henka_sandbox3d_foosball_rules_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sandbox3d_foosball_rules_tests)
add_test(NAME henka_sandbox3d_foosball_rules_tests COMMAND henka_sandbox3d_foosball_rules_tests)

add_executable(henka_sandbox3d_air_hockey_rules_tests
    ../examples/sandbox3d/air_hockey_rules.c
    test_sandbox3d_air_hockey_rules.c)
target_link_libraries(henka_sandbox3d_air_hockey_rules_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sandbox3d_air_hockey_rules_tests)
add_test(NAME henka_sandbox3d_air_hockey_rules_tests COMMAND henka_sandbox3d_air_hockey_rules_tests)

if(WIN32 AND HENKA_BUILD_CLIENT AND HENKA_BUILD_EXAMPLES)
    add_test(
        NAME henka_process_window_policy_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_henka_process_window_policy_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR}
            -BuildDirectory ${CMAKE_BINARY_DIR})

    add_test(
        NAME henka_ctest_working_directory_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ctest_working_directory_windows.ps1
            -BuildDirectory ${CMAKE_BINARY_DIR})

    add_test(
        NAME henka_editor_typography_package_policy_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_editor_typography_package_policy_windows.ps1)

    add_test(
        NAME henka_editor_typography_capture_policy_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_editor_typography_capture_policy_windows.ps1)

    add_test(
        NAME henka_ui_automation_helpers_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_henka_ui_automation_helpers_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})
endif()

if(HENKA_BUILD_CLIENT AND HENKA_BUILD_EXAMPLES)
    if(CMAKE_HOST_WIN32)
        set(HENKA_PNG_TEST_POWERSHELL powershell.exe)
    else()
        find_program(HENKA_PNG_TEST_POWERSHELL NAMES pwsh)
    endif()
    if(HENKA_PNG_TEST_POWERSHELL)
        add_test(NAME henka_showcase_png_writer_tests
            COMMAND "${HENKA_PNG_TEST_POWERSHELL}" -NoProfile -File
                "${CMAKE_CURRENT_SOURCE_DIR}/test_showcase_png_writer.ps1"
                -RepositoryRoot "${CMAKE_SOURCE_DIR}")
    endif()
    add_test(
        NAME henka_sandbox3d_authoring_diagnostics_tests
        COMMAND ${CMAKE_COMMAND}
            -DSANDBOX3D_SOURCE_DIR=${CMAKE_SOURCE_DIR}/examples/sandbox3d
            -DSCRIPTS_DIR=${CMAKE_SOURCE_DIR}/scripts
            -P ${CMAKE_CURRENT_SOURCE_DIR}/test_sandbox3d_authoring_diagnostics.cmake)

    add_test(
        NAME henka_sandbox3d_text_measurement_authority_tests
        COMMAND ${CMAKE_COMMAND}
            -DSANDBOX3D_SOURCE_DIR=${CMAKE_SOURCE_DIR}/examples/sandbox3d
            -DTEXT_AUTHORITY_CHECKER=${CMAKE_CURRENT_SOURCE_DIR}/check_sandbox3d_text_measurement_authority.cmake
            -DUI_TEXT_LAYOUT_SOURCE=${CMAKE_SOURCE_DIR}/engine/src/ui/ui_text_layout.c
            -DNEGATIVE_CONTROL_ROOT=${CMAKE_CURRENT_BINARY_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/test_sandbox3d_text_measurement_authority.cmake)

    add_test(
        NAME henka_sandbox3d_ui_font_scale_resource_transaction_tests
        COMMAND ${CMAKE_COMMAND}
            -DENGINE_SOURCE_DIR=${CMAKE_SOURCE_DIR}/engine/src
            -DENGINE_INCLUDE_DIR=${CMAKE_SOURCE_DIR}/engine/include
            -DSANDBOX3D_SOURCE_DIR=${CMAKE_SOURCE_DIR}/examples/sandbox3d
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_sandbox3d_ui_font_scale_resource_transaction.cmake)

    add_test(
        NAME henka_sandbox3d_editor_typography_integration_tests
        COMMAND ${CMAKE_COMMAND}
            -DSANDBOX3D_SOURCE_DIR=${CMAKE_SOURCE_DIR}/examples/sandbox3d
            -DTYPOGRAPHY_CHECKER=${CMAKE_CURRENT_SOURCE_DIR}/check_sandbox3d_editor_typography_integration.cmake
            -DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/test_sandbox3d_editor_typography_integration.cmake)
endif()

add_executable(henka_sandbox3d_native_scene_geometry_tests
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_native_scene_geometry.c)
target_link_libraries(henka_sandbox3d_native_scene_geometry_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sandbox3d_native_scene_geometry_tests)
add_test(NAME henka_sandbox3d_native_scene_geometry_tests COMMAND henka_sandbox3d_native_scene_geometry_tests)

add_executable(henka_sandbox3d_assembly_join_stage_tests
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_assembly_join_stage.c)
target_link_libraries(henka_sandbox3d_assembly_join_stage_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sandbox3d_assembly_join_stage_tests)
add_test(NAME henka_sandbox3d_assembly_join_stage_tests COMMAND henka_sandbox3d_assembly_join_stage_tests)

add_executable(henka_headless_runtime_tests
    test_headless_runtime.c
)

target_link_libraries(henka_headless_runtime_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_headless_runtime_tests)

add_test(NAME henka_headless_runtime_tests COMMAND henka_headless_runtime_tests)

add_executable(henka_physics_point_impulse_tests test_physics_point_impulse.c)
target_link_libraries(henka_physics_point_impulse_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_physics_point_impulse_tests)
add_test(NAME henka_physics_point_impulse_tests COMMAND henka_physics_point_impulse_tests)
add_executable(henka_physics_angular_separation_tests test_physics_angular_separation.c)
target_link_libraries(henka_physics_angular_separation_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_physics_angular_separation_tests)
add_test(NAME henka_physics_angular_separation_tests COMMAND henka_physics_angular_separation_tests)
add_executable(henka_physics_sphere_contact_tests test_physics_sphere_contact.c)
target_link_libraries(henka_physics_sphere_contact_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_physics_sphere_contact_tests)
add_test(NAME henka_physics_sphere_contact_tests COMMAND henka_physics_sphere_contact_tests)
add_executable(henka_authoring_triangle_geometry_tests test_authoring_triangle_geometry.c)
target_link_libraries(henka_authoring_triangle_geometry_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_triangle_geometry_tests)
add_test(NAME henka_authoring_triangle_geometry_tests COMMAND henka_authoring_triangle_geometry_tests)




add_executable(henka_scene_interaction_target_tests test_scene_interaction_targets.c)
target_link_libraries(henka_scene_interaction_target_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_scene_interaction_target_tests)
add_test(NAME henka_scene_interaction_target_tests COMMAND henka_scene_interaction_target_tests)
add_executable(henka_camera_path_tests test_camera_path.c)
target_link_libraries(henka_camera_path_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_camera_path_tests)
add_test(NAME henka_camera_path_tests COMMAND henka_camera_path_tests)
add_executable(henka_camera_path_continuous_tests test_camera_path_continuous.c
    ../examples/sandbox3d/project_route_travel.c)
target_link_libraries(henka_camera_path_continuous_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_camera_path_continuous_tests)
add_test(NAME henka_camera_path_continuous_tests COMMAND henka_camera_path_continuous_tests)
add_executable(henka_route_point_motion_tests test_route_point_motion.c
    ../examples/sandbox3d/project_route_travel.c)
target_link_libraries(henka_route_point_motion_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_route_point_motion_tests)
add_test(NAME henka_route_point_motion_tests COMMAND henka_route_point_motion_tests)
add_executable(henka_camera_path_filtered_tests test_camera_path_filtered.c)
target_link_libraries(henka_camera_path_filtered_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_camera_path_filtered_tests)
add_test(NAME henka_camera_path_filtered_tests COMMAND henka_camera_path_filtered_tests)
add_executable(henka_route_adjustment_tests test_route_adjustment.c
    ../examples/sandbox3d/project_route_travel.c)
target_link_libraries(henka_route_adjustment_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_route_adjustment_tests)
add_test(NAME henka_route_adjustment_tests COMMAND henka_route_adjustment_tests)
add_executable(henka_route_tilt_tests test_route_tilt.c
    ../examples/sandbox3d/project_route_travel.c)
target_link_libraries(henka_route_tilt_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_route_tilt_tests)
add_test(NAME henka_route_tilt_tests COMMAND henka_route_tilt_tests)
add_executable(henka_sandbox3d_route_travel_tests test_sandbox3d_route_travel.c
    ../examples/sandbox3d/project_route_travel.c)
target_link_libraries(henka_sandbox3d_route_travel_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sandbox3d_route_travel_tests)
add_test(NAME henka_sandbox3d_route_travel_tests COMMAND henka_sandbox3d_route_travel_tests)
add_executable(henka_route_exhaust_contract_tests
    test_route_exhaust_contract.c
    ../examples/sandbox3d/project_route_travel.c
    ${HENKA_ROUTE_EXHAUST_MODEL_SOURCES})
target_link_libraries(henka_route_exhaust_contract_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_route_exhaust_contract_tests)
add_test(NAME henka_route_exhaust_contract_tests COMMAND henka_route_exhaust_contract_tests)
if(HENKA_BUILD_CLIENT)
    add_executable(henka_gamepad_tests test_gamepad.c)
    target_link_libraries(henka_gamepad_tests PRIVATE henka)
    target_include_directories(henka_gamepad_tests PRIVATE ${SDL3_SOURCE_DIR}/include)
    henka_enable_project_warnings(henka_gamepad_tests)
    add_test(NAME henka_gamepad_tests COMMAND henka_gamepad_tests)

    add_executable(henka_camera_path_render_tests test_camera_path_render.c)
    target_link_libraries(henka_camera_path_render_tests PRIVATE henka)
    henka_enable_project_warnings(henka_camera_path_render_tests)
    add_test(NAME henka_camera_path_render_tests COMMAND henka_camera_path_render_tests)
    add_executable(henka_route_rig_light_render_tests test_route_rig_light_render.c
        ../examples/sandbox3d/project_route_travel.c)
    target_link_libraries(henka_route_rig_light_render_tests PRIVATE henka)
    henka_enable_project_warnings(henka_route_rig_light_render_tests)
    add_test(NAME henka_route_rig_light_render_tests COMMAND henka_route_rig_light_render_tests)
    set_tests_properties(henka_route_rig_light_render_tests PROPERTIES TIMEOUT 90)
endif()

add_executable(henka_ray_triangle_tests test_ray_triangle.c)
target_link_libraries(henka_ray_triangle_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_ray_triangle_tests)
add_test(NAME henka_ray_triangle_tests COMMAND henka_ray_triangle_tests)

add_executable(henka_scene_geometry_batch_tests test_scene_geometry_batch.c)
target_link_libraries(henka_scene_geometry_batch_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_scene_geometry_batch_tests)
add_test(NAME henka_scene_geometry_batch_tests COMMAND henka_scene_geometry_batch_tests)

add_executable(henka_system_integrity_tests test_system_integrity.c)
target_link_libraries(henka_system_integrity_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_system_integrity_tests)
add_test(NAME henka_system_integrity_tests COMMAND henka_system_integrity_tests)

# Standalone independent oracles for shared allocation, path and size contracts.
add_executable(henka_contract_boundary_tests test_contract_boundaries.c)
target_link_libraries(henka_contract_boundary_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_contract_boundary_tests)
add_test(NAME henka_contract_boundary_tests COMMAND henka_contract_boundary_tests)

add_executable(henka_resource_tests test_resources.c)
target_link_libraries(henka_resource_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_resource_tests)
add_test(NAME henka_resource_tests COMMAND henka_resource_tests)

# Reuse the exact package Base64 sources without requiring a compiler to accept
# a string literal beyond C17's minimum supported translation length. Generate
# a test-only character array in the build tree; the fixtures stay authoritative.
set(henka_audio_fixture_header "#ifndef HENKA_TEST_AUDIO_FIXTURE_CHARS_H\n#define HENKA_TEST_AUDIO_FIXTURE_CHARS_H\n")
foreach(audio_format IN ITEMS ogg mp3 flac)
    set(fixture_path "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/audio_fixture_${audio_format}.b64")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${fixture_path}")
    file(READ "${fixture_path}" fixture_quoted)
    string(STRIP "${fixture_quoted}" fixture_quoted)
    if(NOT fixture_quoted MATCHES "^\"[A-Za-z0-9+/]+=?=?\"$")
        message(FATAL_ERROR "Invalid quoted audio fixture: ${fixture_path}")
    endif()
    string(LENGTH "${fixture_quoted}" fixture_length)
    math(EXPR fixture_length "${fixture_length} - 2")
    math(EXPR fixture_remainder "${fixture_length} % 4")
    if(NOT fixture_remainder EQUAL 0)
        message(FATAL_ERROR "Invalid Base64 audio fixture length: ${fixture_path}")
    endif()
    string(SUBSTRING "${fixture_quoted}" 1 ${fixture_length} fixture_encoded)
    string(APPEND henka_audio_fixture_header "static const char test_compressed_${audio_format}_base64[] = {\n")
    set(fixture_offset 0)
    while(fixture_offset LESS fixture_length)
        string(SUBSTRING "${fixture_encoded}" ${fixture_offset} 64 fixture_row)
        string(REGEX REPLACE "(.)" "'\\1', " fixture_row "${fixture_row}")
        string(APPEND henka_audio_fixture_header "    ${fixture_row}\n")
        math(EXPR fixture_offset "${fixture_offset} + 64")
    endwhile()
    string(APPEND henka_audio_fixture_header "    0\n};\n")
endforeach()
string(APPEND henka_audio_fixture_header "#endif\n")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/audio_fixture_chars.h"
    CONTENT "${henka_audio_fixture_header}" @ONLY)

add_executable(henka_audio_tests
    test_audio.c
)

target_link_libraries(henka_audio_tests
    PRIVATE
        henka_runtime
)

target_include_directories(henka_audio_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
henka_enable_project_warnings(henka_audio_tests)

add_test(NAME henka_audio_tests COMMAND henka_audio_tests)

add_executable(henka_weather_asset_tests test_weather_asset.c)
target_link_libraries(henka_weather_asset_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_weather_asset_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_weather_asset_tests)
add_test(NAME henka_weather_asset_tests COMMAND henka_weather_asset_tests)

add_executable(henka_weather_track_tests test_weather_track.c)
target_link_libraries(henka_weather_track_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_weather_track_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_weather_track_tests)
add_test(NAME henka_weather_track_tests COMMAND henka_weather_track_tests)

add_executable(henka_solar_position_tests test_solar_position.c)
target_link_libraries(henka_solar_position_tests PRIVATE henka_runtime)
if(NOT WIN32)
    target_link_libraries(henka_solar_position_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_solar_position_tests)
add_test(NAME henka_solar_position_tests COMMAND henka_solar_position_tests)

add_executable(henka_lunar_position_tests test_lunar_position.c)
target_link_libraries(henka_lunar_position_tests PRIVATE henka_runtime)
if(NOT WIN32)
    target_link_libraries(henka_lunar_position_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_lunar_position_tests)
add_test(NAME henka_lunar_position_tests COMMAND henka_lunar_position_tests)

add_executable(henka_celestial_clock_tests test_celestial_clock.c)
target_link_libraries(henka_celestial_clock_tests PRIVATE henka_runtime)
if(NOT WIN32)
    target_link_libraries(henka_celestial_clock_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_celestial_clock_tests)
add_test(NAME henka_celestial_clock_tests COMMAND henka_celestial_clock_tests)

add_executable(henka_celestial_asset_tests test_celestial_asset.c)
target_link_libraries(henka_celestial_asset_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_celestial_asset_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_celestial_asset_tests)
add_test(NAME henka_celestial_asset_tests COMMAND henka_celestial_asset_tests)

add_executable(henka_star_catalog_raster_tests test_star_catalog_raster.c)
target_link_libraries(henka_star_catalog_raster_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_catalog_raster_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_catalog_raster_tests)
add_test(NAME henka_star_catalog_raster_tests COMMAND henka_star_catalog_raster_tests)

add_executable(henka_star_catalog_asset_tests test_star_catalog_asset.c)
target_link_libraries(henka_star_catalog_asset_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_catalog_asset_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_catalog_asset_tests)
add_test(NAME henka_star_catalog_asset_tests COMMAND henka_star_catalog_asset_tests)

add_executable(henka_confined_asset_paths_tests test_confined_asset_paths.c)
target_link_libraries(henka_confined_asset_paths_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_confined_asset_paths_tests)
set(confined_asset_importer_arg)
if(TARGET henka_star_catalog_import)
    set(confined_asset_importer_arg "-DIMPORTER=$<TARGET_FILE:henka_star_catalog_import>")
endif()
add_test(NAME henka_confined_asset_paths_tests
    COMMAND "${CMAKE_COMMAND}"
        "-DPROBE=$<TARGET_FILE:henka_confined_asset_paths_tests>"
        "-DROOT=${CMAKE_BINARY_DIR}"
        ${confined_asset_importer_arg}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/test_confined_asset_paths.cmake")
set_tests_properties(henka_confined_asset_paths_tests PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP: native symbolic link privilege unavailable")


add_executable(henka_star_catalog_tests test_star_catalog.c)
target_link_libraries(henka_star_catalog_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_catalog_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_catalog_tests)
add_test(NAME henka_star_catalog_tests COMMAND henka_star_catalog_tests)

add_executable(henka_star_precession_tests test_star_precession.c)
target_link_libraries(henka_star_precession_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_precession_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_precession_tests)
add_test(NAME henka_star_precession_tests COMMAND henka_star_precession_tests)

add_executable(henka_celestial_geometry_tests test_celestial_geometry.c)
target_link_libraries(henka_celestial_geometry_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_celestial_geometry_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_celestial_geometry_tests)
add_test(NAME henka_celestial_geometry_tests COMMAND henka_celestial_geometry_tests)

add_executable(henka_celestial_preview_tests test_celestial_preview.c)
target_include_directories(henka_celestial_preview_tests PRIVATE ../examples/weather_workbench)
target_link_libraries(henka_celestial_preview_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_celestial_preview_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_celestial_preview_tests)
add_test(NAME henka_celestial_preview_tests COMMAND henka_celestial_preview_tests)

add_executable(henka_celestial_fields_tests test_celestial_fields.c)
target_link_libraries(henka_celestial_fields_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_celestial_fields_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_celestial_fields_tests)
add_test(NAME henka_celestial_fields_tests COMMAND henka_celestial_fields_tests)

add_executable(henka_weather_timeline_view_tests test_weather_timeline_view.c)
henka_enable_project_warnings(henka_weather_timeline_view_tests)
add_test(NAME henka_weather_timeline_view_tests COMMAND henka_weather_timeline_view_tests)

add_executable(henka_scene_document_tests
    test_scene_document.c
)

target_link_libraries(henka_scene_document_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_scene_document_tests)

add_test(NAME henka_scene_document_tests COMMAND henka_scene_document_tests)

add_executable(henka_scene_weather_binding_tests test_scene_weather_binding.c)
target_link_libraries(henka_scene_weather_binding_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_scene_weather_binding_tests)
add_test(NAME henka_scene_weather_binding_tests COMMAND henka_scene_weather_binding_tests)


add_executable(henka_script_host_tests
    test_script_host.c
)

target_link_libraries(henka_script_host_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_script_host_tests)

add_test(NAME henka_script_host_tests COMMAND henka_script_host_tests)

add_executable(henka_dialogue_asset_tests test_dialogue_asset.c)
target_link_libraries(henka_dialogue_asset_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_dialogue_asset_tests)
add_test(NAME henka_dialogue_asset_tests COMMAND henka_dialogue_asset_tests)

add_executable(henka_dialogue_tests test_dialogue.c)
target_link_libraries(henka_dialogue_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_dialogue_tests)
add_test(NAME henka_dialogue_tests COMMAND henka_dialogue_tests)

add_executable(henka_script_state_tests
    test_script_state.c
)

target_link_libraries(henka_script_state_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_script_state_tests)

add_test(NAME henka_script_state_tests COMMAND henka_script_state_tests)

add_executable(henka_script_runtime_tests
    test_script_runtime.c
)

target_link_libraries(henka_script_runtime_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_script_runtime_tests)

add_test(NAME henka_script_runtime_tests COMMAND henka_script_runtime_tests)

add_executable(henka_script_backend_tests
    test_script_backends.c
)

target_link_libraries(henka_script_backend_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_script_backend_tests)

add_test(NAME henka_script_backend_tests COMMAND henka_script_backend_tests)

add_executable(henka_lua_backend_tests
    test_lua_backend.c
)

target_link_libraries(henka_lua_backend_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_lua_backend_tests)

add_test(NAME henka_lua_backend_tests COMMAND henka_lua_backend_tests)

add_executable(henka_script_asset_tests
    test_script_asset.c
)

target_link_libraries(henka_script_asset_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_script_asset_tests)

add_test(NAME henka_script_asset_tests COMMAND henka_script_asset_tests)
add_executable(henka_script_save_contract_tests test_script_save_contract.c)
target_link_libraries(henka_script_save_contract_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_script_save_contract_tests)
add_test(NAME henka_script_save_contract_tests COMMAND henka_script_save_contract_tests)


add_executable(henka_script_source_tests
    test_script_source.c
)

target_link_libraries(henka_script_source_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_script_source_tests)

add_test(NAME henka_script_source_tests COMMAND henka_script_source_tests)

add_executable(henka_sandbox3d_script_editor_tests
    ../examples/sandbox3d/script_editor_model.c
    test_script_editor.c
)

target_include_directories(henka_sandbox3d_script_editor_tests
    PRIVATE
        ../examples/sandbox3d
)

target_link_libraries(henka_sandbox3d_script_editor_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_sandbox3d_script_editor_tests)

add_test(
    NAME henka_sandbox3d_script_editor_tests
    COMMAND henka_sandbox3d_script_editor_tests
)

if(HENKA_ENABLE_LUA)
    add_executable(henka_dialogue_script_bridge_tests test_dialogue_script_bridge.c)
    target_link_libraries(henka_dialogue_script_bridge_tests PRIVATE henka_runtime)
    henka_enable_project_warnings(henka_dialogue_script_bridge_tests)
    add_test(NAME henka_dialogue_script_bridge_tests COMMAND henka_dialogue_script_bridge_tests)
endif()

add_executable(henka_scene_behavior_runtime_tests
    test_scene_behavior_runtime.c
)

target_link_libraries(henka_scene_behavior_runtime_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_scene_behavior_runtime_tests)

add_test(NAME henka_scene_behavior_runtime_tests COMMAND henka_scene_behavior_runtime_tests)

add_executable(henka_henkascript_tests
    test_henkascript.c
)

target_link_libraries(henka_henkascript_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_henkascript_tests)

add_test(NAME henka_henkascript_tests COMMAND henka_henkascript_tests)

if(HENKA_BUILD_CLIENT)
    add_executable(henka_sandbox3d_scene_document_bridge_tests
        ../examples/sandbox3d/scene_document_bridge.c
        ../examples/sandbox3d/project_path.c
        test_sandbox3d_scene_document_bridge.c
    )

    target_link_libraries(henka_sandbox3d_scene_document_bridge_tests
        PRIVATE
            henka
    )

    henka_enable_project_warnings(henka_sandbox3d_scene_document_bridge_tests)

    add_test(
        NAME henka_sandbox3d_scene_document_bridge_tests
        COMMAND henka_sandbox3d_scene_document_bridge_tests
    )
endif()

if(HENKA_BUILD_CLIENT)
add_executable(henka_sandbox3d_mcp_server_tests
    ../examples/sandbox3d/mcp_server.c
    test_sandbox3d_mcp_server.c
)

target_link_libraries(henka_sandbox3d_mcp_server_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_sandbox3d_mcp_server_tests)

add_test(
    NAME henka_sandbox3d_mcp_server_tests
    COMMAND henka_sandbox3d_mcp_server_tests
)

add_executable(henka_sandbox3d_play_session_tests
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/project_path.c
    test_sandbox3d_play_session.c
)

target_link_libraries(henka_sandbox3d_play_session_tests
    PRIVATE
        henka
)

henka_enable_project_warnings(henka_sandbox3d_play_session_tests)

add_test(
    NAME henka_sandbox3d_play_session_tests
    COMMAND henka_sandbox3d_play_session_tests
)

add_executable(henka_sandbox3d_project_player_tests
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_scene_catalog.c
    ../examples/sandbox3d/project_progress.c
    ../examples/sandbox3d/project_routes.c
    ../examples/sandbox3d/project_screen_runtime.c
    ../examples/sandbox3d/project_route_travel.c
    ${HENKA_ROUTE_EXHAUST_MODEL_SOURCES}
    ${HENKA_ROUTE_EXHAUST_RENDER_SOURCES}
    ../examples/sandbox3d/project_save_transaction.c
    ../examples/sandbox3d/audio_runtime.c
    ../examples/sandbox3d/editor_font_bootstrap.c
    ../examples/sandbox3d/editor_automation_frame_capture.c
    test_sandbox3d_project_player.c)
target_link_libraries(henka_sandbox3d_project_player_tests PRIVATE henka)
if(TARGET SDL3::SDL3)
    target_link_libraries(henka_sandbox3d_project_player_tests PRIVATE SDL3::SDL3)
elseif(TARGET SDL3::SDL3-static)
    target_link_libraries(henka_sandbox3d_project_player_tests PRIVATE SDL3::SDL3-static)
endif()
if(WIN32)
    target_link_libraries(henka_sandbox3d_project_player_tests PRIVATE shell32)
endif()
henka_enable_project_warnings(henka_sandbox3d_project_player_tests)
add_test(NAME henka_sandbox3d_project_player_tests COMMAND henka_sandbox3d_project_player_tests)
set_tests_properties(henka_sandbox3d_project_player_tests PROPERTIES
    ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 45)

add_test(NAME henka_sandbox3d_project_routed_weather_tests
    COMMAND henka_sandbox3d_project_player_tests --test-routed-weather)
set_tests_properties(henka_sandbox3d_project_routed_weather_tests PROPERTIES
    ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 180)

add_test(NAME henka_sandbox3d_project_route_travel_tests
    COMMAND henka_sandbox3d_project_player_tests --test-route-travel)
set_tests_properties(henka_sandbox3d_project_route_travel_tests PROPERTIES
    ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 180)

add_test(NAME henka_sandbox3d_project_route_visual_rig_tests
    COMMAND henka_sandbox3d_project_player_tests --test-route-visual-rig)
set_tests_properties(henka_sandbox3d_project_route_visual_rig_tests PROPERTIES
    ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 180)

add_test(NAME henka_sandbox3d_project_route_rig_lights_tests
    COMMAND henka_sandbox3d_project_player_tests --test-route-rig-lights)
set_tests_properties(henka_sandbox3d_project_route_rig_lights_tests PROPERTIES
    ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 180)

add_test(NAME henka_sandbox3d_project_route_rig_articulation_tests
    COMMAND henka_sandbox3d_project_player_tests --test-route-rig-articulation)
set_tests_properties(henka_sandbox3d_project_route_rig_articulation_tests PROPERTIES
    ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 180)

add_executable(henka_sandbox3d_game_authoring_native_geometry_tests
    ../examples/sandbox3d/native_authoring_project.c
    ../examples/sandbox3d/object_details_tools.c
    ../examples/sandbox3d/object_authoring_tools.c
    ../examples/sandbox3d/authoring_asset_document.c
    ../examples/sandbox3d/terrain_scene_transition.c
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_game_authoring_native_geometry.c)
target_link_libraries(henka_sandbox3d_game_authoring_native_geometry_tests PRIVATE henka)
henka_enable_project_warnings(henka_sandbox3d_game_authoring_native_geometry_tests)
add_test(NAME henka_sandbox3d_game_authoring_native_geometry_tests COMMAND henka_sandbox3d_game_authoring_native_geometry_tests)

# Actual perspective GL weather/surface-history integration. Uses an owned
# temporary capture directory and retires it after successful verification.
add_executable(henka_weather_temporal_history_tests
    test_weather_temporal_history.c)
target_include_directories(henka_weather_temporal_history_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(henka_weather_temporal_history_tests PRIVATE henka)
henka_enable_project_warnings(henka_weather_temporal_history_tests)
add_test(NAME henka_weather_temporal_history_tests COMMAND henka_weather_temporal_history_tests)
set_tests_properties(henka_weather_temporal_history_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Native opaque weather occlusion even when valid perspective depth is near one.
add_executable(henka_weather_depth_occlusion_tests test_weather_depth_occlusion.c)
target_include_directories(henka_weather_depth_occlusion_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(henka_weather_depth_occlusion_tests PRIVATE henka)
henka_enable_project_warnings(henka_weather_depth_occlusion_tests)
add_test(NAME henka_weather_depth_occlusion_tests COMMAND henka_weather_depth_occlusion_tests)
set_tests_properties(henka_weather_depth_occlusion_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Manual exposure invalidates only differently exposed LDR temporal color.
add_executable(henka_manual_exposure_history_tests test_manual_exposure_history.c)
target_include_directories(henka_manual_exposure_history_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(henka_manual_exposure_history_tests PRIVATE henka)
henka_enable_project_warnings(henka_manual_exposure_history_tests)
add_test(NAME henka_manual_exposure_history_tests COMMAND henka_manual_exposure_history_tests)
set_tests_properties(henka_manual_exposure_history_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Internal exposure measurement/adaptation foundation; not enabled in
# presentation until exposure-aware temporal history and authoring close.
add_executable(henka_exposure_policy_tests test_exposure_policy.c)
target_include_directories(henka_exposure_policy_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(henka_exposure_policy_tests PRIVATE henka)
henka_enable_project_warnings(henka_exposure_policy_tests)
add_test(NAME henka_exposure_policy_tests COMMAND henka_exposure_policy_tests)

add_executable(henka_exposure_gpu_tests test_exposure_gpu.c)
target_include_directories(henka_exposure_gpu_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src" ${SDL3_SOURCE_DIR}/include)
target_link_libraries(henka_exposure_gpu_tests PRIVATE henka)
if(WIN32)
    target_link_libraries(henka_exposure_gpu_tests PRIVATE opengl32)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(henka_exposure_gpu_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_exposure_gpu_tests)
add_test(NAME henka_exposure_gpu_tests COMMAND henka_exposure_gpu_tests)
set_tests_properties(henka_exposure_gpu_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Native production presentation shader: full-resolution texel boundaries and history rejection.
add_executable(henka_temporal_texel_boundary_tests test_temporal_texel_boundaries.c)
target_include_directories(henka_temporal_texel_boundary_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src" ${SDL3_SOURCE_DIR}/include)
target_link_libraries(henka_temporal_texel_boundary_tests PRIVATE henka)
if(WIN32)
    target_link_libraries(henka_temporal_texel_boundary_tests PRIVATE opengl32)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(henka_temporal_texel_boundary_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_temporal_texel_boundary_tests)
add_test(NAME henka_temporal_texel_boundary_tests COMMAND henka_temporal_texel_boundary_tests)
set_tests_properties(henka_temporal_texel_boundary_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Actual basic-lit fragment output: transparent coverage and the HDR attachment contract.
add_executable(henka_renderer_blended_coverage_mrt_tests test_renderer_blended_coverage_mrt.c)
target_include_directories(henka_renderer_blended_coverage_mrt_tests PRIVATE ${SDL3_SOURCE_DIR}/include)
target_link_libraries(henka_renderer_blended_coverage_mrt_tests PRIVATE henka)
if(WIN32)
    target_link_libraries(henka_renderer_blended_coverage_mrt_tests PRIVATE opengl32)
else()
    target_link_libraries(henka_renderer_blended_coverage_mrt_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_renderer_blended_coverage_mrt_tests)
add_test(NAME henka_renderer_blended_coverage_mrt_tests COMMAND henka_renderer_blended_coverage_mrt_tests)
set_tests_properties(henka_renderer_blended_coverage_mrt_tests PROPERTIES
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Native exact neutral glass transport and actual rendered scene compositing.
add_executable(henka_renderer_neutral_thin_glass_tests test_renderer_neutral_thin_glass_transport.c)
target_include_directories(henka_renderer_neutral_thin_glass_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src" ${SDL3_SOURCE_DIR}/include)
target_link_libraries(henka_renderer_neutral_thin_glass_tests PRIVATE henka)
if(WIN32)
    target_link_libraries(henka_renderer_neutral_thin_glass_tests PRIVATE opengl32)
else()
    target_link_libraries(henka_renderer_neutral_thin_glass_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_renderer_neutral_thin_glass_tests)
add_test(NAME henka_renderer_neutral_thin_glass_tests COMMAND henka_renderer_neutral_thin_glass_tests)
set_tests_properties(henka_renderer_neutral_thin_glass_tests PROPERTIES
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Compare settled temporal edge reconstruction with its current-only
# control and an independently rendered higher-resolution reference.
add_executable(henka_temporal_edge_quality_tests test_temporal_edge_quality.c)
target_include_directories(henka_temporal_edge_quality_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(henka_temporal_edge_quality_tests PRIVATE henka)
henka_enable_project_warnings(henka_temporal_edge_quality_tests)
add_test(NAME henka_temporal_edge_quality_tests COMMAND henka_temporal_edge_quality_tests)
set_tests_properties(henka_temporal_edge_quality_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")


# Native HDR saturation and nonnegative bloom radiance regression.
add_executable(henka_bloom_radiance_tests test_bloom_radiance.c)
target_include_directories(henka_bloom_radiance_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(henka_bloom_radiance_tests PRIVATE henka)
henka_enable_project_warnings(henka_bloom_radiance_tests)
add_test(NAME henka_bloom_radiance_tests COMMAND henka_bloom_radiance_tests)
set_tests_properties(henka_bloom_radiance_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Execute production HDR extraction against independent area-integrated
# pixels and the continuous soft-knee response.
add_executable(henka_bloom_extraction_tests test_bloom_extraction.c)
target_include_directories(henka_bloom_extraction_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src" ${SDL3_SOURCE_DIR}/include)
target_link_libraries(henka_bloom_extraction_tests PRIVATE henka)
if(WIN32)
    target_link_libraries(henka_bloom_extraction_tests PRIVATE opengl32)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(henka_bloom_extraction_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_bloom_extraction_tests)
add_test(NAME henka_bloom_extraction_tests COMMAND henka_bloom_extraction_tests)
set_tests_properties(henka_bloom_extraction_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

add_executable(henka_sandbox3d_game_authoring_tests
    ../examples/sandbox3d/document_transition.c
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/script_editor_model.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    ../examples/sandbox3d/scene_name_editor.c
    test_sandbox3d_game_authoring.c
)

target_link_libraries(henka_sandbox3d_game_authoring_tests
    PRIVATE
        henka
)

henka_enable_project_warnings(henka_sandbox3d_game_authoring_tests)

add_test(
    NAME henka_sandbox3d_game_authoring_tests
    COMMAND henka_sandbox3d_game_authoring_tests
)

add_executable(henka_sandbox3d_weather_binding_tests
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_weather_binding.c
)
target_include_directories(henka_sandbox3d_weather_binding_tests PRIVATE ../examples/sandbox3d)
target_link_libraries(henka_sandbox3d_weather_binding_tests PRIVATE henka)
henka_enable_project_warnings(henka_sandbox3d_weather_binding_tests)
add_test(NAME henka_sandbox3d_weather_binding_tests COMMAND henka_sandbox3d_weather_binding_tests)

add_executable(henka_sandbox3d_weather_playback_tests
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_weather_playback.c
)
target_include_directories(henka_sandbox3d_weather_playback_tests PRIVATE ../examples/sandbox3d "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(henka_sandbox3d_weather_playback_tests PRIVATE henka)
henka_enable_project_warnings(henka_sandbox3d_weather_playback_tests)
add_test(NAME henka_sandbox3d_weather_playback_tests COMMAND henka_sandbox3d_weather_playback_tests)
add_test(NAME henka_sandbox3d_weather_playback_render_tests COMMAND henka_sandbox3d_weather_playback_tests --render)
set_tests_properties(henka_sandbox3d_weather_playback_render_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

add_executable(henka_sandbox3d_terrain_scene_transition_tests
    ../examples/sandbox3d/terrain_scene_transition.c
    test_sandbox3d_terrain_scene_transition.c
)

target_link_libraries(henka_sandbox3d_terrain_scene_transition_tests
    PRIVATE
        henka
)

henka_enable_project_warnings(henka_sandbox3d_terrain_scene_transition_tests)

add_test(
    NAME henka_sandbox3d_terrain_scene_transition_tests
    COMMAND henka_sandbox3d_terrain_scene_transition_tests
)

add_executable(henka_sandbox3d_game_authoring_camera_tests
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_game_authoring_camera.c
)

target_link_libraries(henka_sandbox3d_game_authoring_camera_tests
    PRIVATE
        henka
)

henka_enable_project_warnings(henka_sandbox3d_game_authoring_camera_tests)

add_test(
    NAME henka_sandbox3d_game_authoring_camera_tests
    COMMAND henka_sandbox3d_game_authoring_camera_tests
)

add_executable(henka_sandbox3d_game_authoring_hierarchy_tests
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_game_authoring_hierarchy.c
)

target_link_libraries(henka_sandbox3d_game_authoring_hierarchy_tests
    PRIVATE
        henka
)

henka_enable_project_warnings(henka_sandbox3d_game_authoring_hierarchy_tests)

add_test(
    NAME henka_sandbox3d_game_authoring_hierarchy_tests
    COMMAND henka_sandbox3d_game_authoring_hierarchy_tests
)

add_executable(henka_sandbox3d_project_manifest_tests
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_project_manifest.c
)

target_link_libraries(henka_sandbox3d_project_manifest_tests
    PRIVATE
        henka
)

henka_enable_project_warnings(henka_sandbox3d_project_manifest_tests)

add_test(
    NAME henka_sandbox3d_project_manifest_tests
    COMMAND henka_sandbox3d_project_manifest_tests
)

if(TARGET SDL3::SDL3 OR TARGET SDL3::SDL3-static)
    add_executable(henka_sandbox3d_project_routes_tests
        ../examples/sandbox3d/scene_document_bridge.c
        ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
        ../examples/sandbox3d/game_authoring.c
        ../examples/sandbox3d/assembly_projection.c
        ../examples/sandbox3d/assembly_root_recipe.c
        ../examples/sandbox3d/gait_playback.c
        ../examples/sandbox3d/project_path.c
        ../examples/sandbox3d/project_save_transaction.c
        ../examples/sandbox3d/project_scene_catalog.c
        ../examples/sandbox3d/project_routes.c
        ../examples/sandbox3d/project_route_travel.c
        ${HENKA_ROUTE_EXHAUST_MODEL_SOURCES}
        test_sandbox3d_project_routes.c)
    target_link_libraries(henka_sandbox3d_project_routes_tests PRIVATE henka)
    if(TARGET SDL3::SDL3)
        target_link_libraries(henka_sandbox3d_project_routes_tests PRIVATE SDL3::SDL3)
    else()
        target_link_libraries(henka_sandbox3d_project_routes_tests PRIVATE SDL3::SDL3-static)
    endif()
    henka_enable_project_warnings(henka_sandbox3d_project_routes_tests)
    add_test(NAME henka_sandbox3d_project_routes_tests COMMAND henka_sandbox3d_project_routes_tests)
    add_executable(henka_sandbox3d_project_scene_catalog_tests
        ../examples/sandbox3d/project_path.c
        ../examples/sandbox3d/project_scene_catalog.c
        ../examples/sandbox3d/scene_path_editor.c
        test_sandbox3d_project_scene_catalog.c
    )

    target_link_libraries(henka_sandbox3d_project_scene_catalog_tests
        PRIVATE
            henka
    )
    if(TARGET SDL3::SDL3)
        target_link_libraries(
            henka_sandbox3d_project_scene_catalog_tests PRIVATE SDL3::SDL3)
    else()
        target_link_libraries(
            henka_sandbox3d_project_scene_catalog_tests PRIVATE SDL3::SDL3-static)
    endif()

    henka_enable_project_warnings(henka_sandbox3d_project_scene_catalog_tests)

    add_test(
        NAME henka_sandbox3d_project_scene_catalog_tests
        COMMAND henka_sandbox3d_project_scene_catalog_tests
    )
endif()

add_executable(henka_sandbox3d_scene_hierarchy_projection_tests
    ../examples/sandbox3d/scene_hierarchy_projection.c
    test_sandbox3d_scene_hierarchy_projection.c
)

target_link_libraries(henka_sandbox3d_scene_hierarchy_projection_tests
    PRIVATE
        henka
)

henka_enable_project_warnings(henka_sandbox3d_scene_hierarchy_projection_tests)

add_test(
    NAME henka_sandbox3d_scene_hierarchy_projection_tests
    COMMAND henka_sandbox3d_scene_hierarchy_projection_tests
)

add_executable(henka_sandbox3d_game_authoring_identity_tests
    ../examples/sandbox3d/scene_document_bridge.c
    ../examples/sandbox3d/play_session.c
    ../examples/sandbox3d/air_hockey_rules.c
    ../examples/sandbox3d/foosball_rules.c
    ../examples/sandbox3d/game_authoring.c
    ../examples/sandbox3d/assembly_projection.c
    ../examples/sandbox3d/assembly_root_recipe.c
    ../examples/sandbox3d/gait_playback.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/project_save_transaction.c
    test_sandbox3d_game_authoring_identity.c
)

target_link_libraries(henka_sandbox3d_game_authoring_identity_tests
    PRIVATE
        henka
)

henka_enable_project_warnings(henka_sandbox3d_game_authoring_identity_tests)

add_test(
    NAME henka_sandbox3d_game_authoring_identity_tests
    COMMAND henka_sandbox3d_game_authoring_identity_tests
)

endif()

if(HENKA_BUILD_CLIENT)
    add_executable(henka_sandbox3d_audio_runtime_tests
        ../examples/sandbox3d/audio_runtime.c
        test_sandbox3d_audio_runtime.c
    )

    target_link_libraries(henka_sandbox3d_audio_runtime_tests
        PRIVATE
            henka
    )

    target_include_directories(henka_sandbox3d_audio_runtime_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    henka_enable_project_warnings(henka_sandbox3d_audio_runtime_tests)

    add_test(
        NAME henka_sandbox3d_audio_runtime_tests
        COMMAND henka_sandbox3d_audio_runtime_tests
    )
    add_test(NAME henka_sandbox3d_silent_audio_runtime_tests
        COMMAND henka_sandbox3d_audio_runtime_tests --silent)
    set_tests_properties(henka_sandbox3d_silent_audio_runtime_tests PROPERTIES
        ENVIRONMENT "SDL_AUDIODRIVER=henka-intentionally-unavailable-test-driver"
        TIMEOUT 60)
endif()

if(WIN32)
    add_test(
        NAME henka_showcase_generation_cache_contract_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/tests/test_showcase_generation_cache_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_fullscreen_presentation_mapping_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_fullscreen_presentation_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    if(TARGET henka_sandbox3d)
        add_test(
            NAME henka_showcase_asset_generator_tests
            COMMAND powershell.exe -NoProfile -File
                ${CMAKE_SOURCE_DIR}/scripts/test_showcase_assets_windows.ps1
                -OutputDirectory ${CMAKE_BINARY_DIR}/showcase_asset_test
                -BaselineDirectory $<TARGET_FILE_DIR:henka_sandbox3d>/assets/models)

        add_test(
            NAME henka_showcase_asset_cache_reuse_tests
            COMMAND powershell.exe -NoProfile -File
                ${CMAKE_SOURCE_DIR}/scripts/test_showcase_assets_windows.ps1
                -OutputDirectory ${CMAKE_BINARY_DIR}/showcase_asset_test
                -BaselineDirectory $<TARGET_FILE_DIR:henka_sandbox3d>/assets/models
                -RequireVerifiedCacheHit)
        set_tests_properties(henka_showcase_asset_cache_reuse_tests PROPERTIES
            DEPENDS henka_showcase_asset_generator_tests)
    endif()

    add_test(
        NAME henka_showcase_generation_ownership_tests
        COMMAND ${CMAKE_COMMAND}
            -DSANDBOX_CMAKE=${CMAKE_SOURCE_DIR}/examples/sandbox3d/CMakeLists.txt
            -DSHOWCASE_TEST_SCRIPT=${CMAKE_SOURCE_DIR}/scripts/test_showcase_assets_windows.ps1
            -P ${CMAKE_SOURCE_DIR}/tests/check_showcase_generation_ownership.cmake)

    add_test(
        NAME henka_branding_asset_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_branding_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_ssr_roughness_buffer_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ssr_roughness_buffer_windows.ps1)

    add_test(
        NAME henka_ssgi_reference_visual_evidence_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ssgi_reference_visual_evidence_windows.ps1)

    add_test(
        NAME henka_ssgi_motion_reference_visual_evidence_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ssgi_motion_reference_visual_evidence_windows.ps1)

    add_test(
        NAME henka_ssgi_performance_reference_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ssgi_performance_reference_windows.ps1)

    add_test(
        NAME henka_ssgi_probe_readiness_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ssgi_probe_readiness_windows.ps1)

    add_test(
        NAME henka_subsurface_reference_visual_evidence_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_subsurface_reference_visual_evidence_windows.ps1)

    add_test(
        NAME henka_terrain_visual_evidence_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_terrain_visual_evidence_windows.ps1)

    add_test(
        NAME henka_ibl_prefilter_lod_authority_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ibl_prefilter_lod_authority_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_reflection_probe_blending_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_reflection_probe_blending_windows.ps1)

    add_test(
        NAME henka_pbr_ibl_reference_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_pbr_ibl_reference_windows.ps1)

    add_test(
        NAME henka_pbr_color_space_reference_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_pbr_color_space_reference_windows.ps1)

    add_test(
        NAME henka_pbr_energy_reference_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_pbr_energy_reference_windows.ps1)

    add_test(
        NAME henka_realism_reference_visual_evidence_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_realism_reference_visual_evidence_windows.ps1)

    add_test(
        NAME henka_pbr_normal_map_reference_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_pbr_normal_map_reference_windows.ps1)

    add_test(
        NAME henka_pbr_clearcoat_response_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_pbr_clearcoat_response_windows.ps1)

    add_test(
        NAME henka_pbr_reference_lighting_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_pbr_reference_lighting_windows.ps1)

    add_test(
        NAME henka_lighting_shadow_reference_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_lighting_shadow_reference_windows.ps1)

    add_test(
        NAME henka_scene_probe_diffuse_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_scene_probe_diffuse_windows.ps1)

    add_test(
        NAME henka_scene_probe_reference_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_scene_probe_reference_windows.ps1)

    add_test(
        NAME henka_ibl_diagnostic_control_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ibl_diagnostic_controls_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_ibl_environment_fresnel_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ibl_environment_fresnel_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_ibl_fractional_lod_control_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_ibl_fractional_lod_controls_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_reflection_probe_capture_revision_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_reflection_probe_capture_revision_windows.ps1)

    add_test(
        NAME henka_renderer_reflection_probe_capture_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_reflection_probe_capture_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_packaged_startup_readiness_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_packaged_startup_readiness_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_texture_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_texture_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_texture_upload_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_texture_upload_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_mesh_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_mesh_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_terrain_weight_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_terrain_weight_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_resource_context_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_resource_context_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_target_failure_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_target_failure_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_ibl_failure_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_ibl_failure_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_reflection_probe_prefilter_texture_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_reflection_probe_prefilter_texture_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_framebuffer_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_framebuffer_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_frame_abort_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_frame_abort_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_frame_capture_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_frame_capture_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_frame_capture_read_state_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_frame_capture_read_state_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_material_preview_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_material_preview_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_scene_target_retry_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_scene_target_retry_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_temporal_failure_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_temporal_failure_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_renderer_scene_target_limit_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_renderer_scene_target_limits_windows.ps1)
endif()

add_executable(henka_terrain_tests
    test_terrain.c
)

target_link_libraries(henka_terrain_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_tests)

add_test(NAME henka_terrain_tests COMMAND henka_terrain_tests)

add_executable(henka_authoring_mesh_tests
    test_authoring_mesh.c
)

target_link_libraries(henka_authoring_mesh_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_authoring_mesh_tests)

add_test(NAME henka_authoring_mesh_tests COMMAND henka_authoring_mesh_tests)

add_executable(henka_authoring_sweep_tests test_authoring_sweep.c)
target_link_libraries(henka_authoring_sweep_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_sweep_tests)
add_test(NAME henka_authoring_sweep_tests COMMAND henka_authoring_sweep_tests)

add_executable(henka_authoring_morph_tests test_authoring_morph.c)
target_link_libraries(henka_authoring_morph_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_morph_tests)
add_test(NAME henka_authoring_morph_tests COMMAND henka_authoring_morph_tests)

add_executable(henka_authoring_output_tests test_authoring_output.c)
target_include_directories(henka_authoring_output_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/engine/src/mesh)
henka_enable_project_warnings(henka_authoring_output_tests)
add_test(NAME henka_authoring_output_tests COMMAND henka_authoring_output_tests)

add_executable(henka_authoring_production_primitives_tests
    test_authoring_production_primitives.c
)
target_link_libraries(henka_authoring_production_primitives_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_production_primitives_tests)
add_test(NAME henka_authoring_production_primitives_tests
    COMMAND henka_authoring_production_primitives_tests)

add_executable(henka_authoring_stairs_tests test_authoring_stairs.c)
target_link_libraries(henka_authoring_stairs_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_stairs_tests)
add_test(NAME henka_authoring_stairs_tests COMMAND henka_authoring_stairs_tests)

# Object actions are client-owned (engine/src/core/action.c in henka).
# The renderer-free runtime deliberately does not export these functions.
if(HENKA_BUILD_CLIENT)
    add_executable(henka_object_selection_tests test_object_selection.c)
    target_link_libraries(henka_object_selection_tests PRIVATE henka)
    henka_enable_project_warnings(henka_object_selection_tests)
    add_test(NAME henka_object_selection_tests COMMAND henka_object_selection_tests)
endif()

add_executable(henka_authoring_combine_tests test_authoring_combine.c)
target_link_libraries(henka_authoring_combine_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_combine_tests)
add_test(NAME henka_authoring_combine_tests COMMAND henka_authoring_combine_tests)

add_executable(henka_authoring_modifiers_tests test_authoring_modifiers.c)
target_link_libraries(henka_authoring_modifiers_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_modifiers_tests)
add_test(NAME henka_authoring_modifiers_tests COMMAND henka_authoring_modifiers_tests)

add_executable(henka_authoring_sculpt_tests test_authoring_sculpt.c)
target_link_libraries(henka_authoring_sculpt_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_sculpt_tests)
add_test(NAME henka_authoring_sculpt_tests COMMAND henka_authoring_sculpt_tests)

add_executable(henka_authoring_simplify_tests test_authoring_simplify.c)
target_link_libraries(henka_authoring_simplify_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_simplify_tests)
add_test(NAME henka_authoring_simplify_tests COMMAND henka_authoring_simplify_tests)

add_executable(henka_authoring_uv_auto_tests test_authoring_uv_auto.c)
target_link_libraries(henka_authoring_uv_auto_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_uv_auto_tests)
add_test(NAME henka_authoring_uv_auto_tests COMMAND henka_authoring_uv_auto_tests)

add_executable(henka_authoring_architecture_tests test_authoring_architecture.c)
target_link_libraries(henka_authoring_architecture_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_architecture_tests)
add_test(NAME henka_authoring_architecture_tests COMMAND henka_authoring_architecture_tests)

add_executable(henka_authoring_topology_tests
    test_authoring_topology.c
)

target_link_libraries(henka_authoring_topology_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_authoring_topology_tests)

add_test(
    NAME henka_authoring_topology_tests
    COMMAND henka_authoring_topology_tests
)

add_executable(henka_authoring_topology_report
    authoring_topology_report.c
)

target_link_libraries(henka_authoring_topology_report
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_authoring_topology_report)

add_executable(henka_terrain_storage_tests
    test_terrain_storage.c
)

target_link_libraries(henka_terrain_storage_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_storage_tests)

add_test(NAME henka_terrain_storage_tests COMMAND henka_terrain_storage_tests)

add_executable(henka_terrain_streaming_tests
    test_terrain_streaming.c
)

target_link_libraries(henka_terrain_streaming_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_streaming_tests)

add_test(NAME henka_terrain_streaming_tests COMMAND henka_terrain_streaming_tests)

add_executable(henka_terrain_edit_tests
    test_terrain_edit.c
)

target_link_libraries(henka_terrain_edit_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_edit_tests)

add_test(NAME henka_terrain_edit_tests COMMAND henka_terrain_edit_tests)

add_executable(henka_terrain_network_tests
    test_terrain_network.c
)

target_link_libraries(henka_terrain_network_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_network_tests)

add_test(NAME henka_terrain_network_tests COMMAND henka_terrain_network_tests)

add_executable(henka_terrain_authority_tests
    test_terrain_authority.c
)

target_link_libraries(henka_terrain_authority_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_authority_tests)

add_test(NAME henka_terrain_authority_tests COMMAND henka_terrain_authority_tests)

add_executable(henka_terrain_server_tests
    test_terrain_server.c
)

target_link_libraries(henka_terrain_server_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_server_tests)

add_test(NAME henka_terrain_server_tests COMMAND henka_terrain_server_tests)

add_executable(henka_terrain_client_tests
    test_terrain_client.c
)
target_link_libraries(henka_terrain_client_tests
    PRIVATE
        henka_runtime
)
henka_enable_project_warnings(henka_terrain_client_tests)
add_test(NAME henka_terrain_client_tests COMMAND henka_terrain_client_tests)

add_executable(henka_terrain_process_client
    terrain_process_client.c
)
target_link_libraries(henka_terrain_process_client
    PRIVATE
        henka_runtime
)
henka_enable_project_warnings(henka_terrain_process_client)

add_executable(henka_terrain_replica_tests
    test_terrain_replica.c
)

target_link_libraries(henka_terrain_replica_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_replica_tests)

add_test(NAME henka_terrain_replica_tests COMMAND henka_terrain_replica_tests)

add_executable(henka_terrain_lod_tests
    test_terrain_lod.c
)

target_link_libraries(henka_terrain_lod_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_lod_tests)

add_test(NAME henka_terrain_lod_tests COMMAND henka_terrain_lod_tests)

add_executable(henka_terrain_collision_tests
    test_terrain_collision.c
)

target_link_libraries(henka_terrain_collision_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_terrain_collision_tests)

add_test(NAME henka_terrain_collision_tests COMMAND henka_terrain_collision_tests)

add_executable(henka_terrain_collision_runtime_tests
    test_terrain_collision_runtime.c
)

target_link_libraries(henka_terrain_collision_runtime_tests
    PRIVATE
        henka_runtime
)

target_include_directories(henka_terrain_collision_runtime_tests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/engine/include
)

henka_enable_project_warnings(henka_terrain_collision_runtime_tests)

add_test(NAME henka_terrain_collision_runtime_tests COMMAND henka_terrain_collision_runtime_tests)

add_executable(henka_terrain_prediction_tests
    test_terrain_prediction.c
)

target_link_libraries(henka_terrain_prediction_tests
    PRIVATE
        henka_runtime
)

target_include_directories(henka_terrain_prediction_tests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/engine/include
)

henka_enable_project_warnings(henka_terrain_prediction_tests)

add_test(NAME henka_terrain_prediction_tests COMMAND henka_terrain_prediction_tests)

add_executable(henka_terrain_physics_tests
    test_terrain_physics.c
)
target_link_libraries(henka_terrain_physics_tests
    PRIVATE
        henka_runtime
)
henka_enable_project_warnings(henka_terrain_physics_tests)
add_test(NAME henka_terrain_physics_tests COMMAND henka_terrain_physics_tests)

add_executable(henka_terrain_workflow_tests
    test_terrain_workflow.c
)
target_link_libraries(henka_terrain_workflow_tests
    PRIVATE
        henka_runtime
)
henka_enable_project_warnings(henka_terrain_workflow_tests)
add_test(NAME henka_terrain_workflow_tests COMMAND henka_terrain_workflow_tests)

add_executable(henka_heightfield_physics_tests
    test_heightfield_physics.c
)

target_link_libraries(henka_heightfield_physics_tests
    PRIVATE
        henka_runtime
)

target_include_directories(henka_heightfield_physics_tests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/engine/include
)

henka_enable_project_warnings(henka_heightfield_physics_tests)

add_test(NAME henka_heightfield_physics_tests COMMAND henka_heightfield_physics_tests)

add_executable(henka_terrain_mesh_tests
    test_terrain_mesh.c
)
target_link_libraries(henka_terrain_mesh_tests
    PRIVATE
        henka_runtime
)
henka_enable_project_warnings(henka_terrain_mesh_tests)
add_test(NAME henka_terrain_mesh_tests COMMAND henka_terrain_mesh_tests)

if(HENKA_BUILD_CLIENT)
add_executable(henka_audio_asset_tests
    test_audio_assets.c
)
target_link_libraries(henka_audio_asset_tests
    PRIVATE
        henka
)
henka_enable_project_warnings(henka_audio_asset_tests)
add_test(NAME henka_audio_asset_tests COMMAND henka_audio_asset_tests)

add_executable(henka_audio_output_tests
    test_audio_output.c
)
target_link_libraries(henka_audio_output_tests
    PRIVATE
        henka
)
target_include_directories(henka_audio_output_tests
    PRIVATE
        ${SDL3_SOURCE_DIR}/include
)
henka_enable_project_warnings(henka_audio_output_tests)
add_test(NAME henka_audio_output_tests COMMAND henka_audio_output_tests)

add_executable(henka_opengl_capability_probe
    test_opengl_capability.c
)
target_link_libraries(henka_opengl_capability_probe
    PRIVATE
        henka
)
henka_enable_project_warnings(henka_opengl_capability_probe)

add_executable(henka_opengl_capability_policy_tests
    test_opengl_capability_policy.c
)
target_link_libraries(henka_opengl_capability_policy_tests
    PRIVATE
        henka
)
henka_enable_project_warnings(henka_opengl_capability_policy_tests)
add_test(NAME henka_opengl_capability_policy_tests COMMAND henka_opengl_capability_policy_tests)

add_executable(henka_terrain_render_tests
    test_terrain_render.c
)
target_link_libraries(henka_terrain_render_tests
    PRIVATE
        henka
)
henka_enable_project_warnings(henka_terrain_render_tests)
add_test(NAME henka_terrain_render_tests COMMAND henka_terrain_render_tests)

# Numerical GPU execution of the production GLSL function against an owned
# depth texture; checks exact centre equivalence plus fractional phases.
add_executable(henka_local_shadow_filter_tests test_local_shadow_filter.c)
target_link_libraries(henka_local_shadow_filter_tests PRIVATE henka)
target_include_directories(henka_local_shadow_filter_tests PRIVATE ${SDL3_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(henka_local_shadow_filter_tests PRIVATE opengl32)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(henka_local_shadow_filter_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_local_shadow_filter_tests)
add_test(NAME henka_local_shadow_filter_tests
    COMMAND henka_local_shadow_filter_tests "${CMAKE_SOURCE_DIR}/assets/shaders/basic_lit.frag")

# Execute both production box-projection paths with native OpenGL against
# an independent ray/box interval oracle, including face-parallel rays.
add_executable(henka_reflection_probe_projection_tests test_reflection_probe_projection.c)
target_link_libraries(henka_reflection_probe_projection_tests PRIVATE henka)
target_include_directories(henka_reflection_probe_projection_tests PRIVATE ${SDL3_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(henka_reflection_probe_projection_tests PRIVATE opengl32)
else()
    target_link_libraries(henka_reflection_probe_projection_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_reflection_probe_projection_tests)
add_test(NAME henka_reflection_probe_projection_tests
    COMMAND henka_reflection_probe_projection_tests "${CMAKE_SOURCE_DIR}/assets/shaders/basic_lit.frag")
set_tests_properties(henka_reflection_probe_projection_tests PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

# Directional map coverage validity and footprint-edge fallback, plus a
# full renderer positive/negative caster scene with native frame evidence.
add_executable(henka_directional_shadow_coverage_tests test_directional_shadow_coverage.c)
target_link_libraries(henka_directional_shadow_coverage_tests PRIVATE henka)
target_include_directories(henka_directional_shadow_coverage_tests PRIVATE ${SDL3_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(henka_directional_shadow_coverage_tests PRIVATE opengl32)
else()
    target_link_libraries(henka_directional_shadow_coverage_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_directional_shadow_coverage_tests)
add_test(NAME henka_directional_shadow_coverage_tests
    COMMAND henka_directional_shadow_coverage_tests "${CMAKE_SOURCE_DIR}/assets/shaders/basic_lit.frag")
set_tests_properties(henka_directional_shadow_coverage_tests PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_executable(henka_directional_shadow_coverage_scene_tests test_directional_shadow_coverage_scene.c)
target_include_directories(henka_directional_shadow_coverage_scene_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(henka_directional_shadow_coverage_scene_tests PRIVATE henka)
henka_enable_project_warnings(henka_directional_shadow_coverage_scene_tests)
add_test(NAME henka_directional_shadow_coverage_scene_tests COMMAND henka_directional_shadow_coverage_scene_tests)
set_tests_properties(henka_directional_shadow_coverage_scene_tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

# Verify real retained UI pixels on visibility transitions, including the
# intentional hidden-overlay contract used by the editor viewport.
add_executable(henka_ui_presentation_visibility_tests test_ui_presentation_visibility.c)
target_link_libraries(henka_ui_presentation_visibility_tests PRIVATE henka)
target_include_directories(henka_ui_presentation_visibility_tests PRIVATE ${SDL3_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(henka_ui_presentation_visibility_tests PRIVATE opengl32)
else()
    target_link_libraries(henka_ui_presentation_visibility_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_ui_presentation_visibility_tests)
add_test(NAME henka_ui_presentation_visibility_tests COMMAND henka_ui_presentation_visibility_tests)
set_tests_properties(henka_ui_presentation_visibility_tests PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_executable(henka_renderer_texture_format_tests
    test_renderer_texture_formats.c
)
target_link_libraries(henka_renderer_texture_format_tests
    PRIVATE
        henka
)
henka_enable_project_warnings(henka_renderer_texture_format_tests)
add_test(NAME henka_renderer_texture_format_tests COMMAND henka_renderer_texture_format_tests)

add_executable(henka_renderer_material_transmission_tests
    test_renderer_material_transmission.c
)
target_link_libraries(henka_renderer_material_transmission_tests PRIVATE henka)
if(WIN32)
    target_link_libraries(henka_renderer_material_transmission_tests PRIVATE opengl32)
else()
    target_link_libraries(henka_renderer_material_transmission_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_renderer_material_transmission_tests)
add_test(NAME henka_renderer_material_transmission_tests COMMAND henka_renderer_material_transmission_tests)
set_tests_properties(henka_renderer_material_transmission_tests PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_executable(henka_renderer_optical_texture_binding_tests test_renderer_optical_texture_binding.c)
target_link_libraries(henka_renderer_optical_texture_binding_tests PRIVATE henka)
if(WIN32)
    target_link_libraries(henka_renderer_optical_texture_binding_tests PRIVATE opengl32)
else()
    target_link_libraries(henka_renderer_optical_texture_binding_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_renderer_optical_texture_binding_tests)
add_test(NAME henka_renderer_optical_texture_binding_tests COMMAND henka_renderer_optical_texture_binding_tests)
set_tests_properties(henka_renderer_optical_texture_binding_tests PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

if(WIN32)
    add_executable(henka_renderer_sky_environment_tests
        test_renderer_sky_environment.c
    )
    target_link_libraries(henka_renderer_sky_environment_tests PRIVATE henka opengl32)
    henka_enable_project_warnings(henka_renderer_sky_environment_tests)
    add_test(NAME henka_renderer_sky_environment_tests COMMAND henka_renderer_sky_environment_tests)
endif()

add_executable(henka_reflection_probe_policy_tests
    test_reflection_probe_policy.c
)
target_link_libraries(henka_reflection_probe_policy_tests
    PRIVATE
        henka
)
henka_enable_project_warnings(henka_reflection_probe_policy_tests)
add_test(NAME henka_reflection_probe_policy_tests COMMAND henka_reflection_probe_policy_tests)

add_executable(henka_renderer_scene_target_policy_tests
    test_renderer_scene_target_policy.c
)
target_link_libraries(henka_renderer_scene_target_policy_tests
    PRIVATE
        henka
)
henka_enable_project_warnings(henka_renderer_scene_target_policy_tests)
add_test(NAME henka_renderer_scene_target_policy_tests COMMAND henka_renderer_scene_target_policy_tests)
endif()

if(HENKA_ENABLE_NETWORK)
add_executable(henka_network_tests
    test_network.c
)

target_link_libraries(henka_network_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_network_tests)

add_test(NAME henka_network_tests COMMAND henka_network_tests)
add_executable(henka_network_codec_contract_tests test_network_codec_contract.c)
target_link_libraries(henka_network_codec_contract_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_network_codec_contract_tests)
add_test(NAME henka_network_codec_contract_tests COMMAND henka_network_codec_contract_tests)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(henka_enet_transport_boundary_tests test_enet_transport_boundary.c)
    target_include_directories(henka_enet_transport_boundary_tests PRIVATE "${enet_SOURCE_DIR}/include")
    target_link_libraries(henka_enet_transport_boundary_tests PRIVATE henka_enet)
    henka_enable_project_warnings(henka_enet_transport_boundary_tests)
    add_test(NAME henka_enet_transport_boundary_tests COMMAND henka_enet_transport_boundary_tests)
endif()
endif()

if(HENKA_BUILD_CLIENT)
add_executable(henka_gltf_scene_rotation_tests test_gltf_scene_rotation.c)
target_link_libraries(henka_gltf_scene_rotation_tests PRIVATE henka)
henka_enable_project_warnings(henka_gltf_scene_rotation_tests)
add_test(NAME henka_gltf_scene_rotation_tests COMMAND henka_gltf_scene_rotation_tests)

add_executable(henka_gltf_vertex_color_tests test_gltf_vertex_color.c)
target_link_libraries(henka_gltf_vertex_color_tests PRIVATE henka)
target_include_directories(henka_gltf_vertex_color_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/src)
henka_enable_project_warnings(henka_gltf_vertex_color_tests)
add_test(NAME henka_gltf_vertex_color_tests COMMAND henka_gltf_vertex_color_tests)
set_tests_properties(henka_gltf_vertex_color_tests PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_executable(henka_mesh_stream_tests test_mesh_stream.c)
target_link_libraries(henka_mesh_stream_tests PRIVATE henka)
target_include_directories(henka_mesh_stream_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/src)
henka_enable_project_warnings(henka_mesh_stream_tests)
add_test(NAME henka_mesh_stream_tests COMMAND henka_mesh_stream_tests)

add_executable(henka_terrain_material_persistence_tests test_terrain_material_persistence.c)
target_link_libraries(henka_terrain_material_persistence_tests PRIVATE henka)
henka_enable_project_warnings(henka_terrain_material_persistence_tests)
add_test(NAME henka_terrain_material_persistence_tests COMMAND henka_terrain_material_persistence_tests)
set_tests_properties(henka_terrain_material_persistence_tests PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_executable(henka_dialogue_ui_tests test_dialogue_ui.c)
target_link_libraries(henka_dialogue_ui_tests PRIVATE henka)
henka_enable_project_warnings(henka_dialogue_ui_tests)
add_test(NAME henka_dialogue_ui_tests COMMAND henka_dialogue_ui_tests)
set_tests_properties(henka_dialogue_ui_tests PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_executable(henka_tests
    ../examples/sandbox3d/editor_automation_frame_capture.c
    ../examples/sandbox3d/editor_controls.c
    ../examples/sandbox3d/editor_ui_state.c
    ../examples/sandbox3d/camera_tools.c
    ../examples/sandbox3d/editor_preferences.c
    ../examples/sandbox3d/editor_font_bootstrap.c
    ../examples/sandbox3d/editor_text_layout.c
    ../examples/sandbox3d/view_compass.c
    ../examples/sandbox3d/object_details_tools.c
    ../examples/sandbox3d/authoring_asset_controller.c
    ../examples/sandbox3d/authoring_asset_document.c
    ../examples/sandbox3d/authoring_asset_commands.c
    ../examples/sandbox3d/authoring_asset_ui.c
    ../examples/sandbox3d/object_authoring_tools.c
    ../examples/sandbox3d/project_path.c
    ../examples/sandbox3d/modeling_operator.c
    ../examples/sandbox3d/modeling_selection.c
    ../examples/sandbox3d/modeling_selection_commands.c
    ../examples/sandbox3d/modeling_selection_scene.c
    ../examples/sandbox3d/modeling_toolbar.c
    ../examples/sandbox3d/asset_browser_tools.c
    ../examples/sandbox3d/interaction_tools.c
    ../examples/sandbox3d/terrain_autosave.c
    ../examples/sandbox3d/physics_tools.c
    ../examples/sandbox3d/studio_environment.c
    ../examples/sandbox3d/workspace_tools.c
    ../examples/sandbox3d/workspace_persistence.c
    ../examples/sandbox3d/editor_layout.c
    ../examples/sandbox3d/scene_object_palette.c
    ../examples/sandbox3d/scene_module_form.c
    ../examples/sandbox3d/editor_numeric_fields.c
    ../examples/sandbox3d/transform_inspector.c
    ../examples/sandbox3d/editor_scale_control.c
    ../examples/sandbox3d/editor_utility_settings_layout.c
    ../examples/sandbox3d/editor_scale_transaction.c
    test_action.c
    test_assets.c
    test_camera.c
    test_editor_controls.c
    test_gizmo.c
    test_input.c
    test_limits.c
    test_sandbox3d_interaction.c
    test_sandbox3d_modeling_selection.c
    test_sandbox3d_physics.c
    test_sandbox3d_workspace.c
    test_sandbox3d_editor_ui.c
    test_sandbox3d_editor_scale_control.c
    test_sandbox3d_automation_frame_capture.c
    test_sandbox3d_editor_font_bootstrap.c
    test_sandbox3d_editor_layout.c
    test_sandbox3d_transform_inspector.c
    test_sandbox3d_camera_tools.c
    test_camera_hardening.c
    test_sandbox3d_object_details.c
    test_sandbox3d_object_authoring.c
    test_sandbox3d_authoring_asset_document.c
    test_sandbox3d_authoring_asset_ui.c
    test_sandbox3d_asset_browser.c
    test_sandbox3d_studio_environment.c
    test_main.c
    test_math.c
    test_material.c
    test_model.c
    test_persistence.c
    test_physics.c
    test_character_controller.c
    test_result.c
    test_memory.c
    test_scene.c
    test_shader.c
    test_ui.c
    test_ui_font.c
    test_platform_display_scale.c
    test_viewport_shading.c
    test_workspace.c
    test_view_compass.c
)

target_link_libraries(henka_tests
    PRIVATE
        henka
)

target_include_directories(henka_tests
    PRIVATE
        ${SDL3_SOURCE_DIR}/include
)

target_compile_definitions(henka_tests
    PRIVATE
        HENKA_SANDBOX3D_TEST_SEAM=1
)

if(HENKA_ENABLE_KTX2_TRANSCODER)
    target_compile_definitions(henka_tests PRIVATE HENKA_WITH_KTX2_TRANSCODER=1)
    target_include_directories(henka_tests PRIVATE ${ktxsoftware_SOURCE_DIR}/include)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(henka_ktx2_admission_tests test_ktx2_admission.c)
        target_compile_definitions(henka_ktx2_admission_tests PRIVATE HENKA_WITH_KTX2_TRANSCODER=1 KHRONOS_STATIC)
        target_include_directories(henka_ktx2_admission_tests PRIVATE "${ktxsoftware_SOURCE_DIR}/include")
        target_link_libraries(henka_ktx2_admission_tests PRIVATE henka)
        target_link_options(henka_ktx2_admission_tests PRIVATE -Wl,--wrap=malloc)
        henka_enable_project_warnings(henka_ktx2_admission_tests)
        add_test(NAME henka_ktx2_admission_tests COMMAND henka_ktx2_admission_tests)
    endif()
    get_target_property(henka_test_ktx_library_type ktx TYPE)
    if(henka_test_ktx_library_type STREQUAL "STATIC_LIBRARY")
        set_property(SOURCE test_assets.c APPEND
            PROPERTY COMPILE_DEFINITIONS KHRONOS_STATIC)
    endif()
endif()

henka_enable_project_warnings(henka_tests)

# The complete object-authoring group already has a dedicated CTest entry
# below. Running it again inside the aggregate consumes most of the Debug
# timeout without adding assertions. The unfiltered command-line aggregate
# remains available for full same-process/manual validation.
add_test(NAME henka_tests COMMAND henka_tests --all-except-group sandbox3d_object_authoring)
add_test(NAME henka_test_group_partition_tests
    COMMAND ${CMAKE_COMMAND}
        "-DTEST_EXECUTABLE=$<TARGET_FILE:henka_tests>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/test_group_partition.cmake")
add_executable(henka_ktx2_mips_tests test_ktx2_mips.c)
target_link_libraries(henka_ktx2_mips_tests PRIVATE henka)
target_include_directories(henka_ktx2_mips_tests PRIVATE ${SDL3_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(henka_ktx2_mips_tests PRIVATE opengl32)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(henka_ktx2_mips_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_ktx2_mips_tests)
add_test(NAME henka_ktx2_mips_tests COMMAND henka_ktx2_mips_tests)
add_executable(henka_texture_stream_tests test_texture_stream.c ../examples/sandbox3d/project_screen_runtime.c)
target_link_libraries(henka_texture_stream_tests PRIVATE henka)
target_include_directories(henka_texture_stream_tests PRIVATE ${SDL3_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(henka_texture_stream_tests PRIVATE opengl32)
else()
    target_link_libraries(henka_texture_stream_tests PRIVATE OpenGL::GL)
endif()
henka_enable_project_warnings(henka_texture_stream_tests)
add_test(NAME henka_texture_stream_tests COMMAND henka_texture_stream_tests)
add_executable(henka_video_avi_tests test_video_avi.c)
target_link_libraries(henka_video_avi_tests PRIVATE henka)
henka_enable_project_warnings(henka_video_avi_tests)
add_test(NAME henka_video_avi_tests COMMAND henka_video_avi_tests)


add_test(NAME henka_character_controller_tests COMMAND henka_tests --group character_controller)
add_test(NAME henka_sandbox3d_object_authoring_tests COMMAND henka_tests --group sandbox3d_object_authoring)
add_test(NAME henka_gizmo_tests COMMAND henka_tests --group gizmo)
add_test(NAME henka_ui_font_tests COMMAND henka_tests --group ui_font)
add_test(NAME henka_sandbox3d_editor_font_bootstrap_tests COMMAND henka_tests --group sandbox3d_editor_font_bootstrap)
add_test(NAME henka_sandbox3d_automation_frame_capture_tests COMMAND henka_tests --group sandbox3d_automation_frame_capture)
add_test(NAME henka_sandbox3d_editor_layout_tests COMMAND henka_tests --group sandbox3d_editor_layout)
add_test(NAME henka_sandbox3d_transform_inspector_tests COMMAND henka_tests --group sandbox3d_transform_inspector)
add_test(NAME henka_platform_display_scale_tests COMMAND henka_tests --group platform_display_scale)
# Keep the fixture lock for the aggregate and its dedicated authoring
# partition; other groups can also use shared relative authoring paths.
# Unrelated focused groups may still run in parallel.
set_tests_properties(henka_tests henka_sandbox3d_object_authoring_tests
    PROPERTIES RESOURCE_LOCK henka_object_authoring_fixtures)
set_tests_properties(henka_ui_font_tests henka_sandbox3d_editor_layout_tests PROPERTIES
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
)
endif()

add_executable(henka_authoring_quad_recovery_tests
    test_authoring_quad_recovery.c
)

target_link_libraries(henka_authoring_quad_recovery_tests
    PRIVATE
        henka_runtime
)

henka_enable_project_warnings(henka_authoring_quad_recovery_tests)

add_test(
    NAME henka_authoring_quad_recovery_tests
    COMMAND henka_authoring_quad_recovery_tests
)

add_executable(henka_authoring_tessellation_tests test_authoring_tessellation.c)
target_link_libraries(henka_authoring_tessellation_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_tessellation_tests)
add_test(NAME henka_authoring_tessellation_tests COMMAND henka_authoring_tessellation_tests)

add_executable(henka_subdivision_boundary_tests test_subdivision_boundary.c)
target_link_libraries(henka_subdivision_boundary_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_subdivision_boundary_tests)
add_test(NAME henka_subdivision_boundary_tests COMMAND henka_subdivision_boundary_tests)

add_executable(henka_sandbox3d_editor_memory_status_tests
    ../examples/sandbox3d/editor_memory_status.c
    test_editor_memory_status.c
)
target_include_directories(henka_sandbox3d_editor_memory_status_tests PRIVATE ../examples/sandbox3d)
target_link_libraries(henka_sandbox3d_editor_memory_status_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sandbox3d_editor_memory_status_tests)
add_test(NAME henka_sandbox3d_editor_memory_status_tests COMMAND henka_sandbox3d_editor_memory_status_tests)

add_executable(henka_sandbox3d_editor_numeric_fields_tests
    ../examples/sandbox3d/editor_numeric_fields.c
    test_editor_numeric_fields.c
)
target_include_directories(henka_sandbox3d_editor_numeric_fields_tests PRIVATE ../examples/sandbox3d)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(henka_sandbox3d_editor_numeric_fields_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_sandbox3d_editor_numeric_fields_tests)
add_test(NAME henka_sandbox3d_editor_numeric_fields_tests COMMAND henka_sandbox3d_editor_numeric_fields_tests)

add_executable(henka_sandbox3d_weather_precision_tests
    ../examples/sandbox3d/editor_weather_precision.c
    test_editor_weather_precision.c
)
target_include_directories(henka_sandbox3d_weather_precision_tests PRIVATE ../examples/sandbox3d)
target_link_libraries(henka_sandbox3d_weather_precision_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sandbox3d_weather_precision_tests)
add_test(NAME henka_sandbox3d_weather_precision_tests COMMAND henka_sandbox3d_weather_precision_tests)

# The native weather authoring controller has no renderer/UI dependency.
# Keep its persistence, preview, and rollback regressions in the headless
# sanitizer runtime build, independently of the graphical layout test.
add_executable(henka_sandbox3d_weather_track_editor_tests
    ../examples/sandbox3d/editor_weather_track.c
    test_editor_weather_track.c
)
target_include_directories(henka_sandbox3d_weather_track_editor_tests PRIVATE ../examples/sandbox3d)
target_link_libraries(henka_sandbox3d_weather_track_editor_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_sandbox3d_weather_track_editor_tests)
add_test(NAME henka_sandbox3d_weather_track_editor_tests COMMAND henka_sandbox3d_weather_track_editor_tests)

if(HENKA_BUILD_CLIENT)
    add_executable(henka_sandbox3d_weather_track_layout_tests
        ../examples/sandbox3d/editor_utility_settings_layout.c
        ../examples/sandbox3d/editor_scale_control.c
        test_editor_weather_track_layout.c
    )
    target_include_directories(henka_sandbox3d_weather_track_layout_tests PRIVATE ../examples/sandbox3d)
    target_link_libraries(henka_sandbox3d_weather_track_layout_tests PRIVATE henka)
    henka_enable_project_warnings(henka_sandbox3d_weather_track_layout_tests)
    add_test(NAME henka_sandbox3d_weather_track_layout_tests COMMAND henka_sandbox3d_weather_track_layout_tests)
endif()

add_executable(henka_sandbox3d_capture_options_tests
    ../examples/sandbox3d/capture_options.c
    test_capture_options.c
)
target_include_directories(henka_sandbox3d_capture_options_tests PRIVATE
    ../examples/sandbox3d
    ${PROJECT_SOURCE_DIR}/engine/include
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(henka_sandbox3d_capture_options_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_sandbox3d_capture_options_tests)
add_test(NAME henka_sandbox3d_capture_options_tests COMMAND henka_sandbox3d_capture_options_tests)

add_executable(henka_sandbox3d_realism_detail_tests
    ../examples/sandbox3d/realism_detail.c
    test_realism_detail.c
)

target_include_directories(henka_sandbox3d_realism_detail_tests
    PRIVATE
        ../examples/sandbox3d
)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # This standalone numerical fixture does not link henka_runtime.
    target_link_libraries(henka_sandbox3d_realism_detail_tests PRIVATE m)
endif()

henka_enable_project_warnings(henka_sandbox3d_realism_detail_tests)

add_test(
    NAME henka_sandbox3d_realism_detail_tests
    COMMAND henka_sandbox3d_realism_detail_tests
)

if(WIN32 AND HENKA_BUILD_CLIENT AND HENKA_BUILD_EXAMPLES)
    add_test(
        NAME henka_packaged_log_wait_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_packaged_log_wait_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_sandbox3d_mcp_stdio_smoke
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_sandbox3d_mcp_stdio_windows.ps1
            -SandboxPath $<TARGET_FILE:henka_sandbox3d>
            -CandidateIdentity mcp-ctest-candidate)

    add_test(
        NAME henka_sandbox3d_native_market_startup_smoke
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_sandbox3d_mcp_stdio_windows.ps1
            -SandboxPath $<TARGET_FILE:henka_sandbox3d>
            -NativeMarketFixtureExecutable $<TARGET_FILE:henka_sandbox3d_native_scene_geometry_tests>
            -CandidateIdentity market-ctest-candidate)

    add_test(
        NAME henka_sandbox3d_native_capacity_startup_smoke
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_sandbox3d_mcp_stdio_windows.ps1
            -SandboxPath $<TARGET_FILE:henka_sandbox3d>
            -NativeMarketFixtureExecutable $<TARGET_FILE:henka_sandbox3d_native_scene_geometry_tests>
            -MarketView capacity-shop
            -CandidateIdentity capacity-ctest-candidate)

    foreach(view IN ITEMS shop aisle checkout forecourt)
        add_test(
            NAME henka_sandbox3d_native_store_${view}
            COMMAND powershell.exe -NoProfile -File
                ${CMAKE_SOURCE_DIR}/scripts/test_sandbox3d_mcp_stdio_windows.ps1
                -SandboxPath $<TARGET_FILE:henka_sandbox3d>
                -NativeMarketFixtureExecutable $<TARGET_FILE:henka_sandbox3d_native_scene_geometry_tests>
                -StorePlayExecutable $<TARGET_FILE:henka_sandbox3d_game_authoring_native_geometry_tests>
                -MarketView ${view}
                -CandidateIdentity store-${view}-ctest)
    endforeach()

    add_test(
        NAME henka_sandbox3d_fixture_scope_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_sandbox3d_fixture_scope_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_software_opengl_path_resolution_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_software_opengl_path_resolution_windows.ps1)

    add_test(
        NAME henka_exact_candidate_lifecycle_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_exact_candidate_lifecycle_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_toolchain_resolution_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_henka_toolchain_resolution_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_local_storage_path_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_henka_local_storage_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_cmake_fetch_content_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_henka_cmake_fetch_content_windows.ps1)

    add_test(
        NAME henka_package_user_data_migration_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_package_user_data_migration_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_build_state_lock_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_henka_build_state_lock_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_process_lifetime_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_henka_process_lifetime_windows.ps1
            -RepositoryRoot ${CMAKE_SOURCE_DIR})

    add_test(
        NAME henka_validation_throughput_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_validation_throughput_windows.ps1)

    add_test(
        NAME henka_ui_control_freshness_tests
        COMMAND powershell.exe -NoProfile -File
            ${CMAKE_SOURCE_DIR}/scripts/test_henka_ui_control_freshness_windows.ps1)
endif()

add_executable(henka_texture_descriptor_tests test_texture_descriptor.c)
target_link_libraries(henka_texture_descriptor_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_texture_descriptor_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_texture_descriptor_tests)
add_test(NAME henka_texture_descriptor_tests COMMAND henka_texture_descriptor_tests)

add_executable(henka_scene2d_tests test_scene2d.c)
target_link_libraries(henka_scene2d_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_scene2d_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_scene2d_tests)
add_test(NAME henka_scene2d_tests COMMAND henka_scene2d_tests)

add_executable(henka_scene2d_runtime_tests test_scene2d_runtime.c)
target_link_libraries(henka_scene2d_runtime_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_scene2d_runtime_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_scene2d_runtime_tests)
add_test(NAME henka_scene2d_runtime_tests COMMAND henka_scene2d_runtime_tests)

add_executable(henka_scene_animation2d_tests test_scene_animation2d.c)
target_link_libraries(henka_scene_animation2d_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_scene_animation2d_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_scene_animation2d_tests)
add_test(NAME henka_scene_animation2d_tests COMMAND henka_scene_animation2d_tests)

add_executable(henka_animation_clip_draft_tests test_animation_clip_draft.c)
target_include_directories(henka_animation_clip_draft_tests PRIVATE ${PROJECT_SOURCE_DIR}/examples/animation_workbench)
target_link_libraries(henka_animation_clip_draft_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_animation_clip_draft_tests)
add_test(NAME henka_animation_clip_draft_tests COMMAND henka_animation_clip_draft_tests)

add_executable(henka_animation_numeric_fields_tests test_animation_numeric_fields.c)
target_include_directories(henka_animation_numeric_fields_tests PRIVATE ${PROJECT_SOURCE_DIR}/examples/animation_workbench)
henka_enable_project_warnings(henka_animation_numeric_fields_tests)
add_test(NAME henka_animation_numeric_fields_tests COMMAND henka_animation_numeric_fields_tests)

add_executable(henka_animation2d_asset_tests test_animation2d_asset.c)
target_link_libraries(henka_animation2d_asset_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_animation2d_asset_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_animation2d_asset_tests)
add_test(NAME henka_animation2d_asset_tests COMMAND henka_animation2d_asset_tests)

add_executable(henka_animation2d_asset_file_tests test_animation2d_asset_file.c)
target_link_libraries(henka_animation2d_asset_file_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_animation2d_asset_file_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_animation2d_asset_file_tests)
add_test(NAME henka_animation2d_asset_file_tests COMMAND henka_animation2d_asset_file_tests)

add_executable(henka_animation2d_asset_replay_tests test_animation2d_asset_replay.c)
target_link_libraries(henka_animation2d_asset_replay_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_animation2d_asset_replay_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_animation2d_asset_replay_tests)
add_test(NAME henka_animation2d_asset_replay_tests COMMAND henka_animation2d_asset_replay_tests)

add_executable(henka_animation_graph_draft_tests test_animation_graph_draft.c)
target_include_directories(henka_animation_graph_draft_tests PRIVATE ${PROJECT_SOURCE_DIR}/examples/animation_workbench)
target_link_libraries(henka_animation_graph_draft_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_animation_graph_draft_tests)
add_test(NAME henka_animation_graph_draft_tests COMMAND henka_animation_graph_draft_tests)

add_executable(henka_tilemap2d_sparse_tests test_tilemap2d_sparse.c)
target_link_libraries(henka_tilemap2d_sparse_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_tilemap2d_sparse_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_tilemap2d_sparse_tests)
add_test(NAME henka_tilemap2d_sparse_tests COMMAND henka_tilemap2d_sparse_tests)

add_executable(henka_tileset2d_asset_tests test_tileset2d_asset.c)
target_link_libraries(henka_tileset2d_asset_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_tileset2d_asset_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_tileset2d_asset_tests)
add_test(NAME henka_tileset2d_asset_tests COMMAND henka_tileset2d_asset_tests)

add_executable(henka_tileset2d_asset_file_tests test_tileset2d_asset_file.c)
target_link_libraries(henka_tileset2d_asset_file_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_tileset2d_asset_file_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_tileset2d_asset_file_tests)
add_test(NAME henka_tileset2d_asset_file_tests COMMAND henka_tileset2d_asset_file_tests)

add_executable(henka_tilemap2d_atlas_tests test_tilemap2d_atlas.c)
target_link_libraries(henka_tilemap2d_atlas_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_tilemap2d_atlas_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_tilemap2d_atlas_tests)
add_test(NAME henka_tilemap2d_atlas_tests COMMAND henka_tilemap2d_atlas_tests)

add_executable(henka_tilemap2d_file_tests test_tilemap2d_file.c)
target_link_libraries(henka_tilemap2d_file_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_tilemap2d_file_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_tilemap2d_file_tests)
add_test(NAME henka_tilemap2d_file_tests COMMAND henka_tilemap2d_file_tests)

add_executable(henka_tilemap2d_tests test_tilemap2d.c)
target_link_libraries(henka_tilemap2d_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_tilemap2d_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_tilemap2d_tests)
add_test(NAME henka_tilemap2d_tests COMMAND henka_tilemap2d_tests)

add_executable(henka_tilemap2d_navigation_tests test_tilemap2d_navigation.c)
target_link_libraries(henka_tilemap2d_navigation_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_tilemap2d_navigation_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_tilemap2d_navigation_tests)
add_test(NAME henka_tilemap2d_navigation_tests COMMAND henka_tilemap2d_navigation_tests)

add_executable(henka_tile_navigation_preview_tests ../examples/tilemap_workbench/test_navigation_preview.c)
target_link_libraries(henka_tile_navigation_preview_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_tile_navigation_preview_tests)
add_test(NAME henka_tile_navigation_preview_tests COMMAND henka_tile_navigation_preview_tests)

add_executable(henka_physics2d_tests test_physics2d.c)
target_link_libraries(henka_physics2d_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_physics2d_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_physics2d_tests)
add_test(NAME henka_physics2d_tests COMMAND henka_physics2d_tests)

add_executable(henka_physics2d_world_tests test_physics2d_world.c)
target_link_libraries(henka_physics2d_world_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_physics2d_world_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_physics2d_world_tests)
add_test(NAME henka_physics2d_world_tests COMMAND henka_physics2d_world_tests)

add_executable(henka_physics2d_checkpoint_tests test_physics2d_checkpoint.c)
target_link_libraries(henka_physics2d_checkpoint_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_physics2d_checkpoint_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_physics2d_checkpoint_tests)
add_test(NAME henka_physics2d_checkpoint_tests COMMAND henka_physics2d_checkpoint_tests)

add_executable(henka_physics2d_tools_tests test_physics2d_tools.c)
target_link_libraries(henka_physics2d_tools_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_physics2d_tools_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_physics2d_tools_tests)
add_test(NAME henka_physics2d_tools_tests COMMAND henka_physics2d_tools_tests)

# Opt-in CPU benchmark, deliberately excluded from normal CI builds/tests.
add_executable(henka_physics2d_benchmark EXCLUDE_FROM_ALL bench_physics2d.c)
target_link_libraries(henka_physics2d_benchmark PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_physics2d_benchmark PRIVATE m)
endif()
henka_enable_project_warnings(henka_physics2d_benchmark)

# Opt-in 3D runtime benchmark, excluded from ordinary builds and CTest.
add_executable(henka_physics3d_benchmark EXCLUDE_FROM_ALL bench_physics3d.c)
target_link_libraries(henka_physics3d_benchmark PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_physics3d_benchmark PRIVATE m)
endif()
henka_enable_project_warnings(henka_physics3d_benchmark)

add_executable(henka_controller2d_scene_tests test_controller2d_scene.c)
target_link_libraries(henka_controller2d_scene_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_controller2d_scene_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_controller2d_scene_tests)
add_test(NAME henka_controller2d_scene_tests COMMAND henka_controller2d_scene_tests)

if(WIN32 AND HENKA_BUILD_CLIENT)
    add_executable(henka_sprite2d_mesh_tests test_sprite2d_mesh.c)
    target_link_libraries(henka_sprite2d_mesh_tests PRIVATE henka)
    henka_enable_project_warnings(henka_sprite2d_mesh_tests)
    add_test(NAME henka_sprite2d_mesh_tests COMMAND henka_sprite2d_mesh_tests)

    add_executable(henka_sprite2d_renderer_tests test_sprite2d_renderer.c)
    target_link_libraries(henka_sprite2d_renderer_tests PRIVATE henka opengl32)
    henka_enable_project_warnings(henka_sprite2d_renderer_tests)
    add_test(NAME henka_sprite2d_renderer_tests COMMAND henka_sprite2d_renderer_tests)
endif()

# Source-relative test resources are mirrored into the generated CTest root so
# tests can keep using repository paths while running with a canonical-local
# binary working directory. Track the source files as configure dependencies
# so edits refresh the mirror before the next build/test cycle.
file(GLOB_RECURSE HENKA_TEST_SOURCE_RESOURCE_FILES
    CONFIGURE_DEPENDS
    LIST_DIRECTORIES FALSE
    "${PROJECT_SOURCE_DIR}/assets/*"
    "${PROJECT_SOURCE_DIR}/tests/fixtures/*")
if(HENKA_TEST_SOURCE_RESOURCE_FILES)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${HENKA_TEST_SOURCE_RESOURCE_FILES})
endif()
file(COPY "${PROJECT_SOURCE_DIR}/assets" DESTINATION "${CMAKE_BINARY_DIR}")
file(COPY "${PROJECT_SOURCE_DIR}/tests/fixtures" DESTINATION "${CMAKE_BINARY_DIR}/tests")

# Several native test fixtures use build/test_tmp relative to CTest's binary
# directory. Keep that data beneath the canonical-local build root and ensure
# its parent exists before the first test starts (including sanitizer runs).
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/build/test_tmp")

add_executable(henka_scene2d_preview_frame_limit_tests ../examples/scene2d_preview/test_limit.c)
henka_enable_project_warnings(henka_scene2d_preview_frame_limit_tests)
add_test(NAME henka_scene2d_preview_frame_limit_tests COMMAND henka_scene2d_preview_frame_limit_tests)

add_executable(henka_scene2d_preview_history_tests ../examples/scene2d_preview/test_history.c)
target_link_libraries(henka_scene2d_preview_history_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_scene2d_preview_history_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_scene2d_preview_history_tests)
add_test(NAME henka_scene2d_preview_history_tests COMMAND henka_scene2d_preview_history_tests)

add_executable(henka_tilemap_history_tests ../examples/tilemap_workbench/test_tile_history.c)
target_link_libraries(henka_tilemap_history_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_tilemap_history_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_tilemap_history_tests)
add_test(NAME henka_tilemap_history_tests COMMAND henka_tilemap_history_tests)

add_executable(henka_file_publish_new_tests test_file_publish_new.c)
target_link_libraries(henka_file_publish_new_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_file_publish_new_tests)
add_test(NAME henka_file_publish_new_tests COMMAND henka_file_publish_new_tests)

add_executable(henka_scene2d_preview_options_tests ../examples/scene2d_preview/test_preview_options.c)
henka_enable_project_warnings(henka_scene2d_preview_options_tests)
add_test(NAME henka_scene2d_preview_options_tests COMMAND henka_scene2d_preview_options_tests)

add_executable(henka_scene2d_preview_navigation_tests ../examples/scene2d_preview/test_navigation.c)
if(NOT MSVC)
    target_link_libraries(henka_scene2d_preview_navigation_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_scene2d_preview_navigation_tests)
add_test(NAME henka_scene2d_preview_navigation_tests COMMAND henka_scene2d_preview_navigation_tests)

add_executable(henka_tile_rectangle_selection_tests ../examples/tilemap_workbench/test_rectangle_selection.c)
henka_enable_project_warnings(henka_tile_rectangle_selection_tests)
add_test(NAME henka_tile_rectangle_selection_tests COMMAND henka_tile_rectangle_selection_tests)
add_executable(henka_star_catalog_csv_tests ../examples/star_catalog_import/test_star_catalog_csv.c)
target_link_libraries(henka_star_catalog_csv_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_catalog_csv_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_catalog_csv_tests)
add_test(NAME henka_star_catalog_csv_tests COMMAND henka_star_catalog_csv_tests)

add_executable(henka_star_catalog_preview_tests ../examples/star_catalog_preview/test_preview_catalog.c)
target_link_libraries(henka_star_catalog_preview_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_catalog_preview_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_catalog_preview_tests)
add_test(NAME henka_star_catalog_preview_tests COMMAND henka_star_catalog_preview_tests)

add_executable(henka_star_catalog_atmosphere_tests test_star_catalog_atmosphere.c)
target_link_libraries(henka_star_catalog_atmosphere_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_catalog_atmosphere_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_catalog_atmosphere_tests)
add_test(NAME henka_star_catalog_atmosphere_tests COMMAND henka_star_catalog_atmosphere_tests)

add_executable(henka_star_preview_observation_tests ../examples/star_catalog_preview/test_preview_observation.c)
target_link_libraries(henka_star_preview_observation_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_preview_observation_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_preview_observation_tests)
add_test(NAME henka_star_preview_observation_tests COMMAND henka_star_preview_observation_tests)

add_executable(henka_star_preview_projection_tests ../examples/star_catalog_preview/test_preview_projection.c)
target_link_libraries(henka_star_preview_projection_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_star_preview_projection_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_star_preview_projection_tests)
add_test(NAME henka_star_preview_projection_tests COMMAND henka_star_preview_projection_tests)

if(TARGET henka_tileset2d_tool)
    add_test(NAME henka_tileset2d_tool_tests
        COMMAND "${CMAKE_COMMAND}"
            "-DTOOL=$<TARGET_FILE:henka_tileset2d_tool>"
            "-DROOT=${CMAKE_BINARY_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/test_tileset2d_tool.cmake")
endif()

add_executable(henka_play2d_clock_tests ../examples/scene2d_preview/test_play_clock.c)
target_link_libraries(henka_play2d_clock_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_play2d_clock_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_play2d_clock_tests)
add_test(NAME henka_play2d_clock_tests COMMAND henka_play2d_clock_tests)

if(TARGET henka_player2d_tool)
    add_executable(henka_player2d_tool_fixture test_player2d_tool_fixture.c)
    target_link_libraries(henka_player2d_tool_fixture PRIVATE henka_runtime)
    if(NOT MSVC)
        target_link_libraries(henka_player2d_tool_fixture PRIVATE m)
    endif()
    henka_enable_project_warnings(henka_player2d_tool_fixture)
    add_test(NAME henka_player2d_tool_tests COMMAND "${CMAKE_COMMAND}"
        "-DTOOL=$<TARGET_FILE:henka_player2d_tool>"
        "-DFIXTURE=$<TARGET_FILE:henka_player2d_tool_fixture>"
        "-DROOT=${CMAKE_BINARY_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/test_player2d_tool.cmake")
endif()

add_executable(henka_skeleton_tests test_skeleton.c)
target_link_libraries(henka_skeleton_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_skeleton_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_skeleton_tests)
add_test(NAME henka_skeleton_tests COMMAND henka_skeleton_tests)

add_executable(henka_skin_binding_tests test_skin_binding.c)
target_link_libraries(henka_skin_binding_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_skin_binding_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_skin_binding_tests)
add_test(NAME henka_skin_binding_tests COMMAND henka_skin_binding_tests)

add_executable(henka_skeletal_animation_tests test_skeletal_animation.c)
target_link_libraries(henka_skeletal_animation_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_skeletal_animation_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_skeletal_animation_tests)
add_test(NAME henka_skeletal_animation_tests COMMAND henka_skeletal_animation_tests)

add_executable(henka_skeletal_player_tests test_skeletal_player.c)
target_link_libraries(henka_skeletal_player_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_skeletal_player_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_skeletal_player_tests)
add_test(NAME henka_skeletal_player_tests COMMAND henka_skeletal_player_tests)


add_executable(henka_authoring_vegetation_tests test_authoring_vegetation.c)
target_link_libraries(henka_authoring_vegetation_tests PRIVATE henka_runtime)
henka_enable_project_warnings(henka_authoring_vegetation_tests)
add_test(NAME henka_authoring_vegetation_tests COMMAND henka_authoring_vegetation_tests)

add_executable(henka_authoring_curbside_tests test_authoring_curbside.c)
target_link_libraries(henka_authoring_curbside_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_authoring_curbside_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_authoring_curbside_tests)
add_test(NAME henka_authoring_curbside_tests COMMAND henka_authoring_curbside_tests)

add_executable(henka_authoring_module_join_tests test_authoring_module_join.c)
target_link_libraries(henka_authoring_module_join_tests PRIVATE henka_runtime)
if(NOT MSVC)
    target_link_libraries(henka_authoring_module_join_tests PRIVATE m)
endif()
henka_enable_project_warnings(henka_authoring_module_join_tests)
add_test(NAME henka_authoring_module_join_tests COMMAND henka_authoring_module_join_tests)

if(HENKA_BUILD_CLIENT)
    add_executable(henka_sandbox3d_assembly_root_recipe_tests
        ../examples/sandbox3d/assembly_root_recipe.c
        ../examples/sandbox3d/scene_document_bridge.c
        ../examples/sandbox3d/project_path.c
        test_sandbox3d_assembly_root_recipe.c
    )
    target_link_libraries(henka_sandbox3d_assembly_root_recipe_tests PRIVATE henka)
    henka_enable_project_warnings(henka_sandbox3d_assembly_root_recipe_tests)
    add_test(NAME henka_sandbox3d_assembly_root_recipe_tests COMMAND henka_sandbox3d_assembly_root_recipe_tests)
endif()

# Keep this block after every add_test call so late registrations receive the
# same canonical-local working-directory and timeout contract.
get_property(HENKA_TEST_NAMES DIRECTORY PROPERTY TESTS)
if(HENKA_TEST_NAMES)
    set(HENKA_TEST_WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    set_tests_properties(
        ${HENKA_TEST_NAMES}
        PROPERTIES
            WORKING_DIRECTORY "${HENKA_TEST_WORKING_DIRECTORY}"
            TIMEOUT 300)
endif()
