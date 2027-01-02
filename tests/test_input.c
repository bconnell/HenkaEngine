#include "test_suite.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <SDL3/SDL.h>

#include <henka/engine.h>
#include <henka/input.h>

#include "../engine/src/henka_internal.h"

static bool push_pinch(SDL_EventType type,SDL_WindowID window,float scale)
{
    SDL_Event e={0};
    e.type=type;e.pinch.windowID=window;e.pinch.scale=scale;
    return SDL_PushEvent(&e);
}
static bool push_focus(SDL_EventType type,SDL_WindowID window)
{
    SDL_Event e={0};e.type=type;e.window.windowID=window;
    return SDL_PushEvent(&e);
}
static bool test_native_pinch_routing(henka_engine* engine)
{
    henka_platform_frame_state frame;
    int windows_count=0;
    SDL_Window** windows=SDL_GetWindows(&windows_count);
    if (!windows || windows_count!=1)
    {
        SDL_free(windows);return false;
    }
    const SDL_WindowID id=SDL_GetWindowID(windows[0]);
    SDL_free(windows);
    if (id==0U || henka_platform_poll_events(engine->platform,&engine->input,&frame)!=HENKA_SUCCESS)
        return false;
    /* Route real SDL queue events through the native platform owner. No
     * physical touchpad/Windows driver is inferred from synthetic events. */
    if (!push_focus(SDL_EVENT_WINDOW_FOCUS_GAINED,id) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,1.2f) ||
        henka_platform_poll_events(engine->platform,&engine->input,&frame)!=HENKA_SUCCESS ||
        henka_input_get_pinch(engine).active)
        return false;
    if (!push_pinch(SDL_EVENT_PINCH_BEGIN,id,0.0f) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,1.25f) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,0.8f) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,1.1f) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,0.0f) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,NAN) ||
        henka_platform_poll_events(engine->platform,&engine->input,&frame)!=HENKA_SUCCESS)
        return false;
    henka_input_pinch pinch=henka_input_get_pinch(engine);
    if (!pinch.began || !pinch.active || pinch.ended ||
        fabsf(pinch.logarithmic_scale-logf(1.1f))>0.00001f)
        return false;
    const SDL_WindowID other=id==UINT32_MAX?id-1U:id+1U;
    if (!push_pinch(SDL_EVENT_PINCH_UPDATE,other,4.0f) ||
        henka_platform_poll_events(engine->platform,&engine->input,&frame)!=HENKA_SUCCESS ||
        henka_input_get_pinch(engine).active || henka_input_get_pinch(engine).logarithmic_scale!=0.0f)
        return false;
    if (!push_pinch(SDL_EVENT_PINCH_BEGIN,id,0.0f) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,1.5f) ||
        !push_pinch(SDL_EVENT_PINCH_END,id,0.0f) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,2.0f) ||
        henka_platform_poll_events(engine->platform,&engine->input,&frame)!=HENKA_SUCCESS)
        return false;
    pinch=henka_input_get_pinch(engine);
    if (!pinch.began || !pinch.ended || pinch.active ||
        fabsf(pinch.logarithmic_scale-logf(1.5f))>0.00001f)
        return false;
    if (!push_pinch(SDL_EVENT_PINCH_BEGIN,id,0.0f) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,1.5f) ||
        !push_focus(SDL_EVENT_WINDOW_FOCUS_LOST,id) ||
        !push_pinch(SDL_EVENT_PINCH_UPDATE,id,3.0f) ||
        henka_platform_poll_events(engine->platform,&engine->input,&frame)!=HENKA_SUCCESS)
        return false;
    pinch=henka_input_get_pinch(engine);
    return !pinch.active && !pinch.began && !pinch.ended && pinch.logarithmic_scale==0.0f;
}

static void test_default_interaction_binding(void)
{
    henka_engine* engine = NULL;
    henka_engine_config config = {0};
    bool passed = false;
    config.application_name = "Henka interaction binding test";
    config.window_width = 320;
    config.window_height = 240;
    config.window_start_hidden = true;
    config.user_data_base_path = "build/test_tmp";
    if (henka_engine_create(&config, &engine) == HENKA_SUCCESS)
    {
        passed = henka_input_get_action_key_binding_count(engine, HENKA_INPUT_ACTION_INTERACT) == 1U &&
            henka_input_get_action_key_binding(engine, HENKA_INPUT_ACTION_INTERACT, 0U) == HENKA_KEY_F &&
            henka_input_bind_action_key(engine, HENKA_INPUT_ACTION_INTERACT, HENKA_KEY_ENTER) == HENKA_SUCCESS &&
            henka_input_get_action_key_binding(engine, HENKA_INPUT_ACTION_INTERACT, 0U) == HENKA_KEY_ENTER &&
            henka_input_clear_action_bindings(engine, HENKA_INPUT_ACTION_INTERACT) == HENKA_SUCCESS &&
            henka_input_get_action_key_binding_count(engine, HENKA_INPUT_ACTION_INTERACT) == 0U &&
            henka_input_get_action_key_binding(engine, HENKA_INPUT_ACTION_MOVE_UP, 0U) == HENKA_KEY_E &&
            test_native_pinch_routing(engine);
    }
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(passed);
}

void henka_test_input(void)
{
    volatile henka_key key_f = HENKA_KEY_F;
    volatile henka_key key_home = HENKA_KEY_HOME;
    volatile henka_key key_up = HENKA_KEY_UP;
    volatile henka_key key_left_alt = HENKA_KEY_LEFT_ALT;
    henka_engine engine;
    henka_engine_diagnostics diagnostics;
    henka_input_state input;
    henka_tool_window_state tool_window_state;
    henka_window_id chosen_id;
    henka_window_id next_candidate;
    henka_window_id occupied_ids[3];
    henka_result lifecycle_result;
    FILE* automation_file;
    const char* automation_path = "henka_input_automation_test.events";
    int height;
    int width;

    memset(&engine, 0, sizeof(engine));
    engine.exit_requested = true;
    lifecycle_result = henka_engine_begin_run_transition(&engine);
    HENKA_TEST_ASSERT(lifecycle_result == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        engine.run_state ==
        HENKA_ENGINE_RUN_STATE_INITIALIZING);
    HENKA_TEST_ASSERT(!engine.exit_requested);
    HENKA_TEST_ASSERT(
        henka_engine_begin_run_transition(&engine) ==
        HENKA_ERROR_INVALID_ARGUMENT);
    engine.run_state = HENKA_ENGINE_RUN_STATE_RUNNING;
    HENKA_TEST_ASSERT(henka_engine_should_continue_run(&engine));
    engine.exit_requested = true;
    HENKA_TEST_ASSERT(!henka_engine_should_continue_run(&engine));
    henka_engine_finish_run_transition(&engine);
    HENKA_TEST_ASSERT(
        engine.run_state == HENKA_ENGINE_RUN_STATE_STOPPED);
    HENKA_TEST_ASSERT(
        henka_engine_begin_run_transition(&engine) ==
        HENKA_ERROR_INVALID_ARGUMENT);

    memset(&diagnostics, 0x5a, sizeof(diagnostics));
    memset(&input, 0, sizeof(input));
    memset(&tool_window_state, 0, sizeof(tool_window_state));
    tool_window_state.mouse_position = (henka_vec2){12.0f, 34.0f};
    tool_window_state.mouse_wheel_delta = (henka_vec2){1.25f, -2.5f};
    tool_window_state.mouse_left_down = true;
    tool_window_state.mouse_left_pressed = true;
    HENKA_TEST_ASSERT(tool_window_state.mouse_position.x == 12.0f);
    HENKA_TEST_ASSERT(tool_window_state.mouse_position.y == 34.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(tool_window_state.mouse_wheel_delta.x, 1.25f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(tool_window_state.mouse_wheel_delta.y, -2.5f, 0.0001f);
    HENKA_TEST_ASSERT(tool_window_state.mouse_left_down);
    HENKA_TEST_ASSERT(tool_window_state.mouse_left_pressed);
    HENKA_TEST_ASSERT(!tool_window_state.mouse_left_released);
    HENKA_TEST_ASSERT(henka_engine_set_tool_window_position(NULL, 1U, 0, 0) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_engine_set_cursor(NULL, HENKA_CURSOR_DEFAULT) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_engine_set_cursor(&engine, (henka_cursor_shape)99) == HENKA_ERROR_INVALID_ARGUMENT);

    memcpy(engine.input.text_input, "typed", 6U);
    engine.input.text_input_size = 5U;
    HENKA_TEST_ASSERT(strcmp(henka_input_get_text_input(&engine), "typed") == 0);
    HENKA_TEST_ASSERT(henka_input_get_text_input_size(&engine) == 5U);
    henka_input_clear_text_input(&engine);
    HENKA_TEST_ASSERT(henka_input_get_text_input_size(&engine) == 0U);
    HENKA_TEST_ASSERT(henka_input_get_text_input(&engine)[0] == '\0');

    input.keys_down[HENKA_KEY_W] = true;
    input.keys_pressed[HENKA_KEY_W] = true;
    input.mouse_buttons_down[HENKA_MOUSE_BUTTON_LEFT] = true;
    input.mouse_buttons_pressed[HENKA_MOUSE_BUTTON_LEFT] = true;
    input.mouse_delta = (henka_vec2){4.0f, -3.0f};
    input.mouse_wheel_delta = (henka_vec2){1.0f, 2.0f};
    input.pinch = (henka_input_pinch){true,true,false,{10,20},0.5f};
    memcpy(input.text_input, "focus", 6U);
    input.text_input_size = 5U;
    henka_platform_release_input_on_focus_loss(&input);
    HENKA_TEST_ASSERT(!input.keys_down[HENKA_KEY_W]);
    HENKA_TEST_ASSERT(!input.keys_pressed[HENKA_KEY_W]);
    HENKA_TEST_ASSERT(input.keys_released[HENKA_KEY_W]);
    HENKA_TEST_ASSERT(!input.mouse_buttons_down[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT(!input.mouse_buttons_pressed[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT(input.mouse_buttons_released[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_delta.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_delta.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_wheel_delta.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_wheel_delta.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(!input.pinch.active && !input.pinch.began && !input.pinch.ended && input.pinch.logarithmic_scale==0.0f);
    HENKA_TEST_ASSERT(input.text_input_size == 0U);
    HENKA_TEST_ASSERT(input.text_input[0] == '\0');

    occupied_ids[0] = 2U;
    occupied_ids[1] = 3U;
    occupied_ids[2] = UINT32_MAX;
    HENKA_TEST_ASSERT(henka_platform_choose_tool_window_id(
        2U,
        occupied_ids,
        3U,
        &chosen_id,
        &next_candidate));
    HENKA_TEST_ASSERT(chosen_id == 4U);
    HENKA_TEST_ASSERT(next_candidate == 5U);
    occupied_ids[0] = UINT32_MAX;
    occupied_ids[1] = 2U;
    HENKA_TEST_ASSERT(henka_platform_choose_tool_window_id(
        UINT32_MAX,
        occupied_ids,
        2U,
        &chosen_id,
        &next_candidate));
    HENKA_TEST_ASSERT(chosen_id == 3U);
    HENKA_TEST_ASSERT(next_candidate == 4U);
    chosen_id = 77U;
    next_candidate = 88U;
    HENKA_TEST_ASSERT(!henka_platform_choose_tool_window_id(
        2U,
        NULL,
        1U,
        &chosen_id,
        &next_candidate));
    HENKA_TEST_ASSERT(chosen_id == HENKA_INVALID_WINDOW_ID);
    HENKA_TEST_ASSERT(next_candidate == HENKA_INVALID_WINDOW_ID);

    memset(&tool_window_state, 0x5a, sizeof(tool_window_state));
    HENKA_TEST_ASSERT(henka_engine_get_tool_window_state(
        &engine,
        7U,
        &tool_window_state) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(tool_window_state.id == HENKA_INVALID_WINDOW_ID);
    HENKA_TEST_ASSERT(tool_window_state.native_window_id == 0U);
    HENKA_TEST_ASSERT(!tool_window_state.open);
    HENKA_TEST_ASSERT(!tool_window_state.mouse_left_down);

    HENKA_TEST_ASSERT(henka_engine_get_diagnostics(
        &engine,
        &diagnostics) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!diagnostics.multi_window_available);
    HENKA_TEST_ASSERT(!diagnostics.main_window_focused);
    HENKA_TEST_ASSERT(diagnostics.open_tool_window_count == 0U);

    width = 123;
    height = 456;
    HENKA_TEST_ASSERT(henka_engine_get_window_size(
        &engine,
        &width,
        &height) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(width == 0);
    HENKA_TEST_ASSERT(height == 0);
    width = 123;
    height = 456;
    HENKA_TEST_ASSERT(henka_engine_get_framebuffer_size(
        &engine,
        &width,
        &height) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(width == 0);
    HENKA_TEST_ASSERT(height == 0);

    HENKA_TEST_ASSERT(strcmp(henka_input_action_get_name(HENKA_INPUT_ACTION_MOVE_FORWARD), "Move Forward") == 0);
    HENKA_TEST_ASSERT(henka_input_action_find_by_name("move_forward") == HENKA_INPUT_ACTION_MOVE_FORWARD);
    HENKA_TEST_ASSERT(henka_input_action_find_by_name("Move Forward") == HENKA_INPUT_ACTION_MOVE_FORWARD);
    HENKA_TEST_ASSERT(henka_input_action_find_by_name("toggle-mouse-capture") == HENKA_INPUT_ACTION_TOGGLE_MOUSE_CAPTURE);
    HENKA_TEST_ASSERT(key_f != HENKA_KEY_UNKNOWN);
    HENKA_TEST_ASSERT(key_home != HENKA_KEY_UNKNOWN);
    HENKA_TEST_ASSERT(key_up != HENKA_KEY_UNKNOWN);
    HENKA_TEST_ASSERT(henka_input_key_find_by_name("down") == HENKA_KEY_DOWN);
    HENKA_TEST_ASSERT(key_left_alt != HENKA_KEY_UNKNOWN);
    HENKA_TEST_ASSERT(strcmp(henka_input_key_get_name(HENKA_KEY_M), "M") == 0);
    HENKA_TEST_ASSERT(henka_input_key_find_by_name("left_ctrl") == HENKA_KEY_LEFT_CTRL);
    HENKA_TEST_ASSERT(henka_input_mouse_button_find_by_name("Mouse Left") == HENKA_MOUSE_BUTTON_LEFT);
    HENKA_TEST_ASSERT(strcmp(henka_input_action_get_name(HENKA_INPUT_ACTION_MOVE_TOOL), "Move Tool") == 0);
    HENKA_TEST_ASSERT(henka_input_action_find_by_name(NULL) == HENKA_INPUT_ACTION_UNKNOWN);
    HENKA_TEST_ASSERT(henka_input_action_find_by_name("missing") == HENKA_INPUT_ACTION_UNKNOWN);
    HENKA_TEST_ASSERT(strcmp(henka_window_event_route_to_string(HENKA_WINDOW_EVENT_ROUTE_MAIN), "Main") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_window_event_route_to_string(HENKA_WINDOW_EVENT_ROUTE_TOOL), "Tool") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_window_event_route_to_string(HENKA_WINDOW_EVENT_ROUTE_UNKNOWN), "Unknown") == 0);

    HENKA_TEST_ASSERT(henka_input_bind_action_key(
        &engine,
        HENKA_INPUT_ACTION_MOVE_FORWARD,
        HENKA_KEY_W) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_input_get_action_key_binding_count(
        &engine,
        HENKA_INPUT_ACTION_MOVE_FORWARD) == 1U);
    HENKA_TEST_ASSERT(henka_input_get_action_key_binding(
        &engine,
        HENKA_INPUT_ACTION_MOVE_FORWARD,
        0U) == HENKA_KEY_W);

    HENKA_TEST_ASSERT(henka_input_bind_action_key(
        &engine,
        HENKA_INPUT_ACTION_MOVE_FORWARD,
        HENKA_KEY_UNKNOWN) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_input_get_action_key_binding_count(
        &engine,
        HENKA_INPUT_ACTION_MOVE_FORWARD) == 1U);
    HENKA_TEST_ASSERT(henka_input_get_action_key_binding(
        &engine,
        HENKA_INPUT_ACTION_MOVE_FORWARD,
        0U) == HENKA_KEY_W);

    HENKA_TEST_ASSERT(henka_input_bind_action_mouse_button(
        &engine,
        HENKA_INPUT_ACTION_SELECT_TOOL,
        HENKA_MOUSE_BUTTON_RIGHT) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_input_bind_action_mouse_button(
        &engine,
        HENKA_INPUT_ACTION_SELECT_TOOL,
        HENKA_MOUSE_BUTTON_UNKNOWN) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_input_get_action_mouse_button_binding_count(
        &engine,
        HENKA_INPUT_ACTION_SELECT_TOOL) == 1U);
    HENKA_TEST_ASSERT(henka_input_get_action_mouse_button_binding(
        &engine,
        HENKA_INPUT_ACTION_SELECT_TOOL,
        0U) == HENKA_MOUSE_BUTTON_RIGHT);

    memset(&input, 0, sizeof(input));
    HENKA_TEST_ASSERT(!input.automation_input_owned);
#if defined(_WIN32)
    HENKA_TEST_ASSERT(fopen_s(&automation_file, automation_path, "wb") == 0);
#else
    automation_file = fopen(automation_path, "wb");
    HENKA_TEST_ASSERT(automation_file != NULL);
#endif
    HENKA_TEST_ASSERT(automation_file != NULL);
    HENKA_TEST_ASSERT(fputs("move 1 2\n", automation_file) >= 0);
    HENKA_TEST_ASSERT(fclose(automation_file) == 0);
    HENKA_TEST_ASSERT(henka_input_automation_begin(
        &input,
        automation_path));
    HENKA_TEST_ASSERT(input.automation_input_owned);
    HENKA_TEST_ASSERT(henka_input_automation_apply_event(
        &input,
        "move 123.0 234.0"));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_position.x, 123.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_position.y, 234.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_input_automation_apply_event(
        &input,
        "wheel 0.0 -1.0"));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_wheel_delta.y, -1.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_input_automation_apply_event(
        &input,
        "button left down 123.0 234.0"));
    HENKA_TEST_ASSERT(input.mouse_buttons_down[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT(input.mouse_buttons_pressed[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT(henka_input_automation_apply_event(
        &input,
        "button left up 123.0 234.0"));
    HENKA_TEST_ASSERT(!input.mouse_buttons_down[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT(input.mouse_buttons_released[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT(henka_input_automation_apply_event(
        &input,
        "text Rocket Alpha_1"));
    HENKA_TEST_ASSERT(strcmp(input.text_input, "Rocket Alpha_1") == 0);
    HENKA_TEST_ASSERT(input.text_input_size == strlen("Rocket Alpha_1"));
    HENKA_TEST_ASSERT(henka_input_automation_apply_event(
        &input,
        "text  "));
    HENKA_TEST_ASSERT(strcmp(input.text_input, "Rocket Alpha_1 ") == 0);
    HENKA_TEST_ASSERT(henka_input_automation_apply_event(
        &input,
        "text  x"));
    HENKA_TEST_ASSERT(strcmp(input.text_input, "Rocket Alpha_1  x") == 0);
    HENKA_TEST_ASSERT(!henka_input_automation_apply_event(&input, "text"));
    input.mouse_position = (henka_vec2){123.0f, 234.0f};
    input.mouse_delta = (henka_vec2){0.0f, 0.0f};
    input.mouse_buttons_released[HENKA_MOUSE_BUTTON_LEFT] = false;
    HENKA_TEST_ASSERT(!henka_input_automation_apply_event(
        &input,
        "button left sideways 999.0 888.0"));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_position.x, 123.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_position.y, 234.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_delta.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(input.mouse_delta.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(!input.mouse_buttons_down[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT(!input.mouse_buttons_released[HENKA_MOUSE_BUTTON_LEFT]);
    HENKA_TEST_ASSERT(henka_input_automation_apply_event(
        &input,
        "key F5 down"));
    HENKA_TEST_ASSERT(input.keys_pressed[HENKA_KEY_F5]);
    HENKA_TEST_ASSERT(!henka_input_automation_apply_event(
        &input,
        "move 1.0 1.0 trailing"));
    HENKA_TEST_ASSERT(!henka_input_automation_apply_event(
        &input,
        "wheel 0.0 1025.0"));
    HENKA_TEST_ASSERT(!henka_input_automation_apply_event(
        &input,
        "key F5 down trailing"));
    henka_input_automation_release(&input);
    HENKA_TEST_ASSERT(!input.automation_input_owned);
    HENKA_TEST_ASSERT(input.automation_input_path[0] == '\0');
    HENKA_TEST_ASSERT(!henka_input_automation_apply_event(
        &input,
        "move 1.0 1.0"));
    HENKA_TEST_ASSERT(remove(automation_path) == 0);
    test_default_interaction_binding();
}
