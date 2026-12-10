# Interactive diagnostics/authoring sample, opt-in and not packaged.
add_executable(henka_physics2d_workbench EXCLUDE_FROM_ALL main.c)
target_link_libraries(henka_physics2d_workbench PRIVATE henka)
henka_enable_project_warnings(henka_physics2d_workbench)
