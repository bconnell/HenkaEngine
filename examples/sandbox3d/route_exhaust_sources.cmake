# One shared list for standalone player and native contract targets.
set(HENKA_ROUTE_EXHAUST_MODEL_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/route_clock.c"
    "${CMAKE_CURRENT_LIST_DIR}/route_exhaust.c"
    "${CMAKE_CURRENT_LIST_DIR}/vehicle_exhaust.c"
    "${CMAKE_CURRENT_LIST_DIR}/moist_plume.c"
    "${CMAKE_CURRENT_LIST_DIR}/plume_stream.c"
    "${CMAKE_CURRENT_LIST_DIR}/thermal_checkpoint.c"
    "${CMAKE_CURRENT_LIST_DIR}/route_track.c"
    "${CMAKE_CURRENT_LIST_DIR}/route_exhaust_profile.c")
set(HENKA_ROUTE_EXHAUST_RENDER_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/plume_render.c"
    "${CMAKE_CURRENT_LIST_DIR}/project_exhaust_player.c")
