add_executable(henka_dedicated_server
    main.c
)

target_link_libraries(henka_dedicated_server
    PRIVATE
        henka_runtime
)

target_include_directories(henka_dedicated_server
    PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../engine/include
)

henka_enable_project_warnings(henka_dedicated_server)

file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/henka-dedicated-runtime-dlls-$<CONFIG>.txt"
    CONTENT "$<JOIN:$<TARGET_RUNTIME_DLLS:henka_dedicated_server>,\n>")
