#ifndef HENKA_INPUT_H
#define HENKA_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/math.h>
#include <henka/result.h>

typedef enum henka_key
{
    HENKA_KEY_UNKNOWN = 0,
    HENKA_KEY_ESCAPE,
    HENKA_KEY_F,
    HENKA_KEY_W,
    HENKA_KEY_A,
    HENKA_KEY_S,
    HENKA_KEY_D,
    HENKA_KEY_Q,
    HENKA_KEY_E,
    HENKA_KEY_G,
    HENKA_KEY_R,
    HENKA_KEY_M,
    HENKA_KEY_X,
    HENKA_KEY_Y,
    HENKA_KEY_Z,
    HENKA_KEY_ENTER,
    HENKA_KEY_LEFT_CTRL,
    HENKA_KEY_LEFT_ALT,
    HENKA_KEY_LEFT_SHIFT,
    HENKA_KEY_HOME,
    HENKA_KEY_UP,
    HENKA_KEY_DOWN,
    HENKA_KEY_LEFT,
    HENKA_KEY_RIGHT,
    HENKA_KEY_TAB,
    HENKA_KEY_F1,
    HENKA_KEY_F2,
    HENKA_KEY_F3,
    HENKA_KEY_F4,
    HENKA_KEY_F5,
    HENKA_KEY_H,
    HENKA_KEY_BACKSPACE,
    HENKA_KEY_RIGHT_SHIFT,
    HENKA_KEY_RIGHT_CTRL,
    HENKA_KEY_RIGHT_ALT,
    HENKA_KEY_COUNT
} henka_key;

typedef enum henka_mouse_button
{
    HENKA_MOUSE_BUTTON_UNKNOWN = 0,
    HENKA_MOUSE_BUTTON_LEFT,
    HENKA_MOUSE_BUTTON_RIGHT,
    HENKA_MOUSE_BUTTON_MIDDLE,
    HENKA_MOUSE_BUTTON_COUNT
} henka_mouse_button;

typedef enum henka_input_action
{
    HENKA_INPUT_ACTION_UNKNOWN = 0,
    HENKA_INPUT_ACTION_MOVE_FORWARD,
    HENKA_INPUT_ACTION_MOVE_BACK,
    HENKA_INPUT_ACTION_MOVE_LEFT,
    HENKA_INPUT_ACTION_MOVE_RIGHT,
    HENKA_INPUT_ACTION_MOVE_UP,
    HENKA_INPUT_ACTION_MOVE_DOWN,
    HENKA_INPUT_ACTION_INTERACT,
    HENKA_INPUT_ACTION_OPEN_PANELS,
    HENKA_INPUT_ACTION_CHANGE_LAYOUT,
    HENKA_INPUT_ACTION_TOGGLE_MOUSE_CAPTURE,
    HENKA_INPUT_ACTION_SELECT_TOOL,
    HENKA_INPUT_ACTION_MOVE_TOOL,
    HENKA_INPUT_ACTION_ROTATE_TOOL,
    HENKA_INPUT_ACTION_SCALE_TOOL,
    HENKA_INPUT_ACTION_CONSTRAIN_X,
    HENKA_INPUT_ACTION_CONSTRAIN_Y,
    HENKA_INPUT_ACTION_CONSTRAIN_Z,
    HENKA_INPUT_ACTION_CONFIRM_TRANSFORM,
    HENKA_INPUT_ACTION_CANCEL_TRANSFORM,
    HENKA_INPUT_ACTION_SNAP_MODIFIER,
    HENKA_INPUT_ACTION_FINE_ADJUSTMENT_MODIFIER,
    HENKA_INPUT_ACTION_COUNT
} henka_input_action;

#define HENKA_MAX_ACTION_KEY_BINDINGS 2U
#define HENKA_MAX_ACTION_MOUSE_BINDINGS 2U
#define HENKA_INPUT_MAX_TEXT_INPUT_BYTES 256U

struct henka_engine;

bool henka_input_is_key_down(const struct henka_engine* engine, henka_key key);
/* Logical Shift for commands that accept either physical Shift key. */
bool henka_input_is_shift_down(const struct henka_engine* engine);
/* Logical Ctrl for commands that accept either physical Ctrl key.
 * Right Alt is separate: keyboard layouts may use it for AltGr. */
bool henka_input_is_ctrl_down(const struct henka_engine* engine);
bool henka_input_was_key_pressed(const struct henka_engine* engine, henka_key key);
bool henka_input_was_key_released(const struct henka_engine* engine, henka_key key);
bool henka_input_is_mouse_button_down(const struct henka_engine* engine, henka_mouse_button button);
bool henka_input_was_mouse_button_pressed(const struct henka_engine* engine, henka_mouse_button button);
bool henka_input_was_mouse_button_released(const struct henka_engine* engine, henka_mouse_button button);
henka_vec2 henka_input_get_mouse_position(const struct henka_engine* engine);
henka_vec2 henka_input_get_mouse_delta(const struct henka_engine* engine);
henka_vec2 henka_input_get_mouse_wheel_delta(const struct henka_engine* engine);
/* Native pinch gestures are distinct from wheel events. The logarithmic
 * scale is the sum of valid log(scale) updates received this frame.
 * Positive means magnification. Origin is in main-window coordinates and
 * remains fixed for the gesture. Unsupported platforms produce zero state. */
typedef struct henka_input_pinch
{
    bool began;
    bool active;
    bool ended;
    henka_vec2 origin;
    float logarithmic_scale;
} henka_input_pinch;
henka_input_pinch henka_input_get_pinch(const struct henka_engine* engine);
/* Mapped gamepad input is device-local and independent of platform button
 * indices. Sticks use X right/Y down in [-1,1]; triggers use [0,1]. */
typedef enum henka_gamepad_button
{
    HENKA_GAMEPAD_SOUTH = 1U << 0,
    HENKA_GAMEPAD_EAST = 1U << 1,
    HENKA_GAMEPAD_WEST = 1U << 2,
    HENKA_GAMEPAD_NORTH = 1U << 3,
    HENKA_GAMEPAD_BACK = 1U << 4,
    HENKA_GAMEPAD_START = 1U << 5,
    HENKA_GAMEPAD_LEFT_STICK = 1U << 6,
    HENKA_GAMEPAD_RIGHT_STICK = 1U << 7,
    HENKA_GAMEPAD_LEFT_SHOULDER = 1U << 8,
    HENKA_GAMEPAD_RIGHT_SHOULDER = 1U << 9,
    HENKA_GAMEPAD_DPAD_UP = 1U << 10,
    HENKA_GAMEPAD_DPAD_DOWN = 1U << 11,
    HENKA_GAMEPAD_DPAD_LEFT = 1U << 12,
    HENKA_GAMEPAD_DPAD_RIGHT = 1U << 13
} henka_gamepad_button;

typedef struct henka_gamepad_snapshot
{
    bool available; /* Platform gamepad subsystem initialized. */
    bool connected; /* A mapped device is owned by this instance. */
    bool admitted;  /* Focus/ownership and neutral rearming allow input. */
    uint32_t device_id; /* Connection-scoped identity; zero means none. */
    uint16_t vendor_id, product_id;
    henka_vec2 raw_move, raw_look;
    henka_vec2 move, look;
    float left_trigger, right_trigger;
    uint32_t buttons_down, buttons_pressed, buttons_released;
    bool raw_calibrated; /* Explicit per-engine mapping; never guessed. */
} henka_gamepad_snapshot;

/* The default input profile applies radial dead zone 0.16 and response
 * exponents 1.0 (move), 1.55 (look). Call the conditioning helper for
 * alternative preferences. Invalid arguments preserve the output. */
henka_result henka_input_condition_gamepad_stick(henka_vec2 raw,
    float dead_zone, float response_exponent, henka_vec2* out);
henka_gamepad_snapshot henka_input_get_gamepad(const struct henka_engine* engine);
/* Clear current gameplay input and require neutral rearming, without
 * disconnecting the selected controller. Applications use this at their
 * own modal, tool and scene-transition ownership boundaries. */
void henka_input_suspend_gamepad(struct henka_engine* engine);

/* List mapped connection IDs, with a count-only query when ids == NULL and
 * capacity == 0. A too-small buffer returns LIMIT without partial output. */
henka_result henka_input_list_gamepads(const struct henka_engine* engine,
    uint32_t* ids, size_t capacity, size_t* out_count);
/* Zero permits automatic selection. Nonzero explicitly selects a mapped live
 * connection; failed requests retain the active device. */
henka_result henka_input_select_gamepad(struct henka_engine* engine,uint32_t device_id);

/* A connection-scoped device identity and raw control counts. GUID is a
 * 32-character SDL device-family identifier plus terminator, not a serial
 * number. No input is sampled during a metadata-only query. */
typedef struct henka_raw_controller_info
{
    uint32_t device_id;
    uint16_t vendor_id, product_id;
    char guid[33];
    size_t axis_count, button_count, hat_count;
    bool mapped;
} henka_raw_controller_info;

#define HENKA_RAW_CONTROLLER_STICK_AXIS_COUNT 4U
#define HENKA_RAW_CONTROLLER_BUTTON_COUNT 14U
typedef struct henka_raw_controller_layout
{
    /* Absolute raw axis indices in move-x, move-y, look-x, look-y order.
     * Four distinct centered axes are required; inversion is explicit. */
    int stick_axes[HENKA_RAW_CONTROLLER_STICK_AXIS_COUNT];
    uint32_t inverted_axis_mask;
    /* Each index corresponds to the bit position in henka_gamepad_button.
     * -1 leaves that button unmapped. An optional hat maps the four D-pad
     * directions and must not duplicate button mappings for those bits. */
    int buttons[HENKA_RAW_CONTROLLER_BUTTON_COUNT];
    int dpad_hat;
} henka_raw_controller_layout;

henka_result henka_input_list_controllers(const struct henka_engine* engine,
    uint32_t* ids,size_t capacity,size_t* out_count);
/* The owner can query metadata with all arrays NULL and capacities zero.
 * Otherwise provide all present control arrays with sufficient capacities;
 * insufficient capacity or lost focus leaves caller memory unchanged.
 * Raw axes are SDL signed 16-bit values, button values are 0/1 and hat
 * values are directional bit masks. Only explicitly requested devices
 * are sampled, and no physical samples are exposed during owned automation. */
henka_result henka_input_read_raw_controller(const struct henka_engine* engine,
    uint32_t device_id,henka_raw_controller_info* info,
    int16_t* axes,size_t axis_capacity,uint8_t* buttons,size_t button_capacity,
    uint8_t* hats,size_t hat_capacity);
/* Use a user-measured layout on an explicitly identified live device.
 * The mapping is instance-owned, not a global SDL database change; invalid
 * mappings preserve the prior active controller. Analog triggers are not
 * guessed in the raw fallback. SDL mapped input remains the default. */
henka_result henka_input_select_raw_controller(struct henka_engine* engine,
    uint32_t device_id,const henka_raw_controller_layout* layout);

/* Borrowed UTF-8 text received during the current frame. The buffer is
 * bounded, application-local, and replaced at the next frame boundary. */
const char* henka_input_get_text_input(const struct henka_engine* engine);
size_t henka_input_get_text_input_size(const struct henka_engine* engine);
void henka_input_clear_text_input(struct henka_engine* engine);
const char* henka_input_key_get_name(henka_key key);
henka_key henka_input_key_find_by_name(const char* name);
const char* henka_input_mouse_button_get_name(henka_mouse_button button);
henka_mouse_button henka_input_mouse_button_find_by_name(const char* name);
const char* henka_input_action_get_name(henka_input_action action);
henka_input_action henka_input_action_find_by_name(const char* name);
henka_result henka_input_clear_action_bindings(struct henka_engine* engine, henka_input_action action);
henka_result henka_input_bind_action_key(struct henka_engine* engine, henka_input_action action, henka_key key);
henka_result henka_input_bind_action_mouse_button(struct henka_engine* engine, henka_input_action action, henka_mouse_button button);
henka_result henka_input_add_action_key_binding(struct henka_engine* engine, henka_input_action action, henka_key key);
henka_result henka_input_add_action_mouse_button_binding(struct henka_engine* engine, henka_input_action action, henka_mouse_button button);
size_t henka_input_get_action_key_binding_count(const struct henka_engine* engine, henka_input_action action);
henka_key henka_input_get_action_key_binding(const struct henka_engine* engine, henka_input_action action, size_t index);
size_t henka_input_get_action_mouse_button_binding_count(const struct henka_engine* engine, henka_input_action action);
henka_mouse_button henka_input_get_action_mouse_button_binding(const struct henka_engine* engine, henka_input_action action, size_t index);
void henka_input_consume_key_press(struct henka_engine* engine, henka_key key);
bool henka_input_action_is_down(const struct henka_engine* engine, henka_input_action action);
bool henka_input_action_was_pressed(const struct henka_engine* engine, henka_input_action action);
bool henka_input_action_was_released(const struct henka_engine* engine, henka_input_action action);

#endif
