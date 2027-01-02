include("${CMAKE_CURRENT_LIST_DIR}/route_exhaust_sources.cmake")

add_executable(henka_sandbox3d
    document_transition.c
    editor_automation_frame_capture.c
    editor_controls.c
    editor_numeric_fields.c
    editor_weather_precision.c
    editor_weather_track.c
    editor_memory_status.c
    editor_ui_state.c
    camera_tools.c
    capture_options.c
    editor_preferences.c
    editor_font_bootstrap.c
    editor_typography_runtime.c
    editor_text_layout.c
    view_compass.c
    asset_browser_tools.c
    authoring_asset_controller.c
    authoring_asset_document.c
    authoring_asset_commands.c
    authoring_asset_ui.c
    object_authoring_tools.c
    modeling_operator.c
    modeling_selection.c
    modeling_selection_commands.c
    modeling_selection_scene.c
    modeling_toolbar.c
    object_details_tools.c
    native_authoring_project.c
    interaction_tools.c
    terrain_autosave.c
    terrain_scene_transition.c
    physics_tools.c
    studio_environment.c
    workspace_tools.c
    workspace_persistence.c
    editor_layout.c
    scene_object_palette.c
    scene_module_form.c
    editor_scale_control.c
    editor_utility_settings_layout.c
    editor_scale_transaction.c
    scene_hierarchy_projection.c
    transform_inspector.c
    scene_document_bridge.c
    play_session.c
    air_hockey_rules.c
    foosball_rules.c
    game_authoring.c
    assembly_projection.c
    gait_playback.c
    project_path.c
    assembly_root_recipe.c
    project_save_transaction.c
    scene_name_editor.c
    scene_path_editor.c
    project_scene_catalog.c
    project_progress.c
    project_routes.c
    project_screen_runtime.c
    project_route_travel.c
    ${HENKA_ROUTE_EXHAUST_MODEL_SOURCES}
    ${HENKA_ROUTE_EXHAUST_RENDER_SOURCES}
    mcp_server.c
    audio_runtime.c
    script_editor_model.c
    script_editor.c
    realism_detail.c
    main.c
)

# Windows editor launches must not create a separate console. SDL_main
# supplies the platform entry point while keeping CLI/pipe-based automation.
if(WIN32)
    set_target_properties(henka_sandbox3d PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_libraries(henka_sandbox3d PRIVATE shell32)
endif()

target_link_libraries(henka_sandbox3d
    PRIVATE
        henka
)

if(TARGET SDL3::SDL3)
    target_link_libraries(henka_sandbox3d PRIVATE SDL3::SDL3)
elseif(TARGET SDL3::SDL3-static)
    target_link_libraries(henka_sandbox3d PRIVATE SDL3::SDL3-static)
endif()

if(HENKA_ENABLE_KTX2_TRANSCODER)
    target_compile_definitions(henka_sandbox3d PRIVATE HENKA_WITH_KTX2_TRANSCODER=1)
    target_include_directories(henka_sandbox3d PRIVATE ${ktxsoftware_SOURCE_DIR}/include)
    get_target_property(henka_sandbox_ktx_library_type ktx TYPE)
    if(henka_sandbox_ktx_library_type STREQUAL "STATIC_LIBRARY")
        set_property(SOURCE main.c APPEND
            PROPERTY COMPILE_DEFINITIONS KHRONOS_STATIC)
    endif()
    target_link_libraries(henka_sandbox3d PRIVATE ktx)
endif()

henka_enable_project_warnings(henka_sandbox3d)
# Declare runtime sidecars through the target graph, not arbitrary files
# beside the executable. A static-only dependency build emits an empty list.
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/henka-sandbox-runtime-dlls-$<CONFIG>.txt"
    CONTENT "$<JOIN:$<TARGET_RUNTIME_DLLS:henka_sandbox3d>,\n>")


# Showcase source assets do not vary by configuration. Keep one generated
# output set for the whole multi-config build tree, then copy it into the
# active executable configuration after that target is built.
set(HENKA_SHOWCASE_ASSET_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/showcase_assets/assets/models")
set(HENKA_SHOWCASE_ASSET_MANIFEST "${CMAKE_CURRENT_BINARY_DIR}/showcase_assets/showcase-assets-manifest.json")

set(HENKA_SHOWCASE_ASSET_FILENAMES
    cheeky_giraffe.gltf
    cheeky_giraffe.bin
    giraffe_base_color.png
    giraffe_detail_normal.png
    giraffe_metallic_roughness.png
    original_realistic_rocket.gltf
    original_realistic_rocket.bin
    rocket_base_color.png
    rocket_detail_normal.png
    rocket_metallic_roughness.png
)
set(HENKA_SHOWCASE_ASSET_OUTPUTS)
foreach(showcase_filename IN LISTS HENKA_SHOWCASE_ASSET_FILENAMES)
    list(APPEND HENKA_SHOWCASE_ASSET_OUTPUTS
        "${HENKA_SHOWCASE_ASSET_OUTPUT_DIRECTORY}/${showcase_filename}")
endforeach()
list(APPEND HENKA_SHOWCASE_ASSET_OUTPUTS "${HENKA_SHOWCASE_ASSET_MANIFEST}")

# Generation is a host action. Preserve Windows PowerShell for the established
# Windows build; PowerShell 7 provides the same portable generator on POSIX.
if(CMAKE_HOST_WIN32)
    set(HENKA_SHOWCASE_POWERSHELL powershell.exe)
else()
    find_program(HENKA_SHOWCASE_POWERSHELL NAMES pwsh)
    if(NOT HENKA_SHOWCASE_POWERSHELL)
        # Configure/headless work can still proceed. The explicit generated
        # asset target will report the missing runtime when invoked.
        set(HENKA_SHOWCASE_POWERSHELL pwsh)
    endif()
endif()

add_custom_command(OUTPUT ${HENKA_SHOWCASE_ASSET_OUTPUTS}
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${HENKA_SHOWCASE_ASSET_OUTPUT_DIRECTORY}"
    COMMAND "${HENKA_SHOWCASE_POWERSHELL}" -NoProfile -File
        ${CMAKE_SOURCE_DIR}/scripts/generate_showcase_assets.ps1
        -OutputDirectory "${HENKA_SHOWCASE_ASSET_OUTPUT_DIRECTORY}"
        -ReuseVerifiedOutput
        -ManifestPath "${HENKA_SHOWCASE_ASSET_MANIFEST}"
    DEPENDS
        ${CMAKE_SOURCE_DIR}/scripts/generate_showcase_assets.ps1
        ${CMAKE_SOURCE_DIR}/scripts/henka_script_common.ps1
        ${CMAKE_SOURCE_DIR}/scripts/showcase_generation_cache.ps1
        ${CMAKE_SOURCE_DIR}/scripts/showcase_png_writer.cs
        ${CMAKE_SOURCE_DIR}/scripts/showcase_png_writer.ps1
    VERBATIM
)
add_custom_target(henka_showcase_asset_generation DEPENDS ${HENKA_SHOWCASE_ASSET_OUTPUTS})
add_dependencies(henka_sandbox3d henka_showcase_asset_generation)

add_custom_command(TARGET henka_sandbox3d POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:henka_sandbox3d>/assets
)

add_custom_command(TARGET henka_sandbox3d POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${HENKA_SHOWCASE_ASSET_OUTPUT_DIRECTORY}
        $<TARGET_FILE_DIR:henka_sandbox3d>/assets/models
)

add_custom_command(TARGET henka_sandbox3d POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E remove_directory
        $<TARGET_FILE_DIR:henka_sandbox3d>/assets/textures/residency
)

# The residency stress run is opt-in. Keep its bounded duplicate fixtures out
# of ordinary Sandbox3D builds and generate them only when the package/stress
# validation target is explicitly requested.
add_custom_target(henka_sandbox3d_residency_fixtures
    COMMAND "${HENKA_SHOWCASE_POWERSHELL}" -NoProfile -File
        ${CMAKE_SOURCE_DIR}/scripts/generate_residency_fixtures_windows.ps1
        -OutputDirectory $<TARGET_FILE_DIR:henka_sandbox3d>/assets/textures/residency
    DEPENDS henka_sandbox3d
    VERBATIM
)
