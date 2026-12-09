# Opt-in native weather authoring sample. Not part of the default build/package.
add_executable(henka_weather_workbench EXCLUDE_FROM_ALL main.c)
target_link_libraries(henka_weather_workbench PRIVATE henka)
henka_enable_project_warnings(henka_weather_workbench)
