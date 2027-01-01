#ifndef SANDBOX3D_PLAY_NAVIGATION_H
#define SANDBOX3D_PLAY_NAVIGATION_H

#include <henka/camera.h>
#include <henka/core.h>
#include <henka/input.h>

/* The caller owns gameplay input admission (dialogue, route, editor tools,
 * and table modes). Both standalone and editor Play share this laptop path. */
static inline bool sandbox3d_play_keyboard_look_held(const struct henka_engine* engine)
{
    return henka_input_is_key_down(engine, HENKA_KEY_LEFT) ||
        henka_input_is_key_down(engine, HENKA_KEY_RIGHT) ||
        henka_input_is_key_down(engine, HENKA_KEY_UP) ||
        henka_input_is_key_down(engine, HENKA_KEY_DOWN);
}

static inline henka_result sandbox3d_play_keyboard_look(henka_camera* camera,
    const struct henka_engine* engine, double elapsed)
{
    const float yaw = (henka_input_is_key_down(engine,HENKA_KEY_LEFT) ? 1.0f : 0.0f) -
        (henka_input_is_key_down(engine,HENKA_KEY_RIGHT) ? 1.0f : 0.0f);
    const float pitch = (henka_input_is_key_down(engine,HENKA_KEY_UP) ? 1.0f : 0.0f) -
        (henka_input_is_key_down(engine,HENKA_KEY_DOWN) ? 1.0f : 0.0f);
    /* Default key-look rate: a quarter-turn per second. This is a control
     * preference, not a resource or simulation capacity limit. */
    return henka_camera_apply_directional_look(camera, yaw, pitch, 90.0f * HENKA_DEG_TO_RAD, elapsed);
}

/* The caller has established player ownership and gameplay admission.
 * Input conditioning is shared with native platform gamepad snapshots. */
static inline henka_vec2 sandbox3d_play_gamepad_move(const struct henka_engine* engine)
{
    const henka_gamepad_snapshot pad=henka_input_get_gamepad(engine);
    return pad.admitted?pad.move:(henka_vec2){0.0f,0.0f};
}
static inline bool sandbox3d_play_gamepad_held(const struct henka_engine* engine)
{
    const henka_gamepad_snapshot pad=henka_input_get_gamepad(engine);
    return pad.admitted&&(pad.move.x!=0.0f||pad.move.y!=0.0f||
        pad.look.x!=0.0f||pad.look.y!=0.0f||pad.buttons_down||
        pad.left_trigger>.05f||pad.right_trigger>.05f);
}
static inline bool sandbox3d_play_gamepad_pressed(const struct henka_engine* engine,uint32_t button)
{
    const henka_gamepad_snapshot pad=henka_input_get_gamepad(engine);
    return pad.admitted&&(pad.buttons_pressed&button)!=0U;
}
static inline bool sandbox3d_play_gamepad_down(const struct henka_engine* engine,uint32_t button)
{
    const henka_gamepad_snapshot pad=henka_input_get_gamepad(engine);
    return pad.admitted&&(pad.buttons_down&button)!=0U;
}
static inline henka_result sandbox3d_play_gamepad_look(henka_camera* camera,
    const struct henka_engine* engine,double elapsed)
{
    const henka_gamepad_snapshot pad=henka_input_get_gamepad(engine);
    if (!pad.admitted || (pad.look.x==0.0f&&pad.look.y==0.0f))
        return HENKA_SUCCESS;
    return henka_camera_apply_directional_look(camera,-pad.look.x,-pad.look.y,2.8f,elapsed);
}

/* Keep the existing RMB-held look in standalone Play. The keyboard binding
 * of the canonical capture action provides a separate explicit toggle. */
static inline bool sandbox3d_play_capture_key(const struct henka_engine* engine, bool pressed)
{
    const size_t count=henka_input_get_action_key_binding_count(engine,HENKA_INPUT_ACTION_TOGGLE_MOUSE_CAPTURE);
    for(size_t i=0U;i<count;++i)
    {
        const henka_key key=henka_input_get_action_key_binding(engine,HENKA_INPUT_ACTION_TOGGLE_MOUSE_CAPTURE,i);
        if(key!=HENKA_KEY_UNKNOWN && (pressed?henka_input_was_key_pressed(engine,key):henka_input_is_key_down(engine,key)))return true;
    }
    return false;
}

#endif
