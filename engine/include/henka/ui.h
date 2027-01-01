#ifndef HENKA_UI_H
#define HENKA_UI_H

#include <stdbool.h>
#include <stddef.h>

#include <henka/math.h>
#include <henka/result.h>

typedef struct henka_ui_context henka_ui_context;

typedef enum henka_ui_theme
{
    HENKA_UI_THEME_LIGHT = 0,
    HENKA_UI_THEME_DARK
} henka_ui_theme;

typedef struct henka_ui_rect
{
    float x;
    float y;
    float width;
    float height;
} henka_ui_rect;

typedef enum henka_ui_border_mask
{
    HENKA_UI_BORDER_NONE = 0,
    HENKA_UI_BORDER_LEFT = 1U << 0,
    HENKA_UI_BORDER_TOP = 1U << 1,
    HENKA_UI_BORDER_RIGHT = 1U << 2,
    HENKA_UI_BORDER_BOTTOM = 1U << 3,
    HENKA_UI_BORDER_ALL =
        HENKA_UI_BORDER_LEFT |
        HENKA_UI_BORDER_TOP |
        HENKA_UI_BORDER_RIGHT |
        HENKA_UI_BORDER_BOTTOM
} henka_ui_border_mask;

typedef struct henka_ui_flow_desc
{
    henka_ui_rect bounds;
    float scroll_offset;
    float row_spacing;
    float indent_width;
} henka_ui_flow_desc;

/* Presentation-only bounded scrolling state. It carries no editor or scene
 * data and can therefore be shared by docked and detached tool surfaces. */
typedef struct henka_ui_scroll_state
{
    float offset;
    float content_height;
    float viewport_height;
} henka_ui_scroll_state;

typedef struct henka_ui_interaction_state
{
    bool hovered;
    bool pressed;
    bool held;
    bool released;
    bool active;
} henka_ui_interaction_state;
typedef enum henka_ui_semantic_color
{
    HENKA_UI_COLOR_NORMAL = 0,
    HENKA_UI_COLOR_MUTED,
    HENKA_UI_COLOR_INFO,
    HENKA_UI_COLOR_ACCENT,
    HENKA_UI_COLOR_SUCCESS,
    HENKA_UI_COLOR_WARNING,
    HENKA_UI_COLOR_ORANGE,
    HENKA_UI_COLOR_DANGER,
    HENKA_UI_COLOR_DISABLED
} henka_ui_semantic_color;

typedef enum henka_ui_navigation_mask
{
    HENKA_UI_NAVIGATION_NONE = 0,
    HENKA_UI_NAVIGATION_UP = 1U << 0,
    HENKA_UI_NAVIGATION_DOWN = 1U << 1,
    HENKA_UI_NAVIGATION_LEFT = 1U << 2,
    HENKA_UI_NAVIGATION_RIGHT = 1U << 3,
    HENKA_UI_NAVIGATION_ENTER = 1U << 4
} henka_ui_navigation_mask;
typedef struct henka_ui_frame_desc
{
    int framebuffer_width;
    int framebuffer_height;
    henka_vec2 mouse_position;
    bool mouse_left_down;
    bool mouse_left_pressed;
    bool mouse_left_released;
    bool navigation_up_pressed;
    bool navigation_down_pressed;
    bool navigation_left_pressed;
    bool navigation_right_pressed;
    bool navigation_enter_pressed;
    bool text_backspace_pressed;
    const char* text_input;
    size_t text_input_size;
} henka_ui_frame_desc;

henka_result henka_ui_flow_begin(
    henka_ui_context* context,
    const henka_ui_flow_desc* desc);
henka_result henka_ui_flow_next_row(
    henka_ui_context* context,
    float row_height,
    size_t indent_level,
    henka_ui_rect* out_bounds,
    bool* out_visible);
henka_result henka_ui_flow_end(
    henka_ui_context* context,
    float* out_content_height);
henka_result henka_ui_scroll_state_set_content(
    henka_ui_scroll_state* state,
    float content_height,
    float viewport_height);
henka_result henka_ui_scroll_state_apply_delta(
    henka_ui_scroll_state* state,
    float delta_pixels);
henka_result henka_ui_scrollbar_thumb_height(
    float content_height,
    float viewport_height,
    float track_height,
    float* out_thumb_height);
henka_result henka_ui_scrollbar_thumb_offset(
    float scroll_offset,
    float content_height,
    float viewport_height,
    float track_height,
    float thumb_height,
    float* out_thumb_offset);
henka_result henka_ui_scroll_state_set_from_scrollbar(
    henka_ui_scroll_state* state,
    float pointer_y,
    float track_y,
    float track_height,
    float thumb_height,
    float grab_offset);
henka_result henka_ui_disclosure_row(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* label,
    bool* expanded,
    bool* out_changed);
henka_result henka_ui_create(henka_ui_context** out_context);
henka_result henka_ui_set_theme(
    henka_ui_context* context,
    henka_ui_theme theme);
henka_ui_theme henka_ui_get_theme(
    const henka_ui_context* context);
void henka_ui_destroy(henka_ui_context* context);
henka_result henka_ui_begin_frame(henka_ui_context* context, const henka_ui_frame_desc* frame_desc);
henka_result henka_ui_end_frame(henka_ui_context* context);
/* Changes panel visibility and invalidates the retained presentation until
 * a new UI frame. Explicit overlay commands in a newly built hidden frame
 * remain renderable. Calling with the current visibility is idempotent. */
void henka_ui_set_visible(henka_ui_context* context, bool visible);
bool henka_ui_is_visible(const henka_ui_context* context);
bool henka_ui_get_wants_mouse(const henka_ui_context* context);
henka_vec2 henka_ui_get_mouse_position(const henka_ui_context* context);
/* Convert a framebuffer-space pointer to the same content-space coordinates
 * used by UI layout and hit testing for this context's active output scale. */
henka_result henka_ui_framebuffer_to_logical(
    const henka_ui_context* context,
    henka_vec2 framebuffer_position,
    henka_vec2* out_logical_position);
const char* henka_ui_get_text_input(
    const henka_ui_context* context,
    size_t* out_text_size);
/* Bounded single-line editable text control. The caller owns `value` and
 * supplies its complete capacity including the NUL terminator. Input is
 * applied transactionally: oversized or control-byte text is rejected without
 * changing the caller buffer. */
henka_result henka_ui_text_field(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    char* value,
    size_t value_capacity,
    bool* out_changed);
henka_result henka_ui_custom_interaction(
    henka_ui_context* context,
    const char* id,
    bool pointer_inside,
    bool enabled,
    henka_ui_interaction_state* out_state);
unsigned int henka_ui_get_consumed_navigation_mask(
    const henka_ui_context* context);
/* Reset retained keyboard focus when entering a distinct interaction scope.
 * A modal can opt into wrapping its current frame's navigation inventory. */
void henka_ui_reset_navigation_focus(henka_ui_context* context);
void henka_ui_set_navigation_wrap(henka_ui_context* context, bool wrap);
/* Restrict keyboard enrollment/activation while drawing other regions.
 * Pointer rendering and activation continue. Enabled by default each frame. */
void henka_ui_set_navigation_enrollment(henka_ui_context* context, bool enabled);
size_t henka_ui_get_draw_rect_count(const henka_ui_context* context);
size_t henka_ui_get_draw_line_count(const henka_ui_context* context);
size_t henka_ui_get_draw_triangle_count(const henka_ui_context* context);
bool henka_ui_rect_contains(henka_ui_rect rect, henka_vec2 point);
henka_result henka_ui_measure_text(const char* text, float scale, int* out_width, int* out_height);
/* Measures text using the same framebuffer-aware readability scale as the
 * renderer for this UI context. Use this when measured bounds control layout
 * for text drawn through the context. */
henka_result henka_ui_measure_text_for_context(
    const henka_ui_context* context,
    const char* text,
    float scale,
    int* out_width,
    int* out_height);
/* Measured UTF-8 wrapping, shared by editor and game interfaces. Explicit
 * newlines are preserved; ordinary whitespace separates words. The same
 * renderer text limit applies to both input and complete wrapped output.
 * On failure out_line_count is zero and out_text must not be consumed. */
henka_result henka_ui_wrap_text(
    const henka_ui_context* context,
    const char* text,
    float maximum_width,
    char* out_text,
    size_t out_capacity,
    size_t* out_line_count);
/* Return the exact logical x position of a UTF-8 byte boundary in a single
 * line, including kerning before the glyph at that boundary. This is the
 * shared position authority for caret, hit testing, and segmented drawing. */
henka_result henka_ui_measure_text_byte_offsets_x_for_context(
    const henka_ui_context* context,
    const char* text,
    size_t text_byte_count,
    const size_t* byte_offsets,
    size_t byte_offset_count,
    float scale,
    float* out_x_positions);
henka_result henka_ui_measure_text_byte_offset_x_for_context(
    const henka_ui_context* context,
    const char* text,
    size_t text_byte_count,
    size_t byte_offset,
    float scale,
    float* out_x);
henka_result henka_ui_overlay_rect(henka_ui_context* context, henka_ui_rect bounds, henka_vec4 color);
/* Ordered, GPU-interpolated linear gradient in the normal UI quad stream.
 * Horizontal is left-to-right; vertical is top-to-bottom. Each endpoint is
 * an explicit RGBA color; no resolution-dependent tiled approximation. */
henka_result henka_ui_overlay_linear_gradient(
    henka_ui_context* context,
    henka_ui_rect bounds,
    henka_vec4 start,
    henka_vec4 end,
    bool vertical);
/* Convert normalized material-linear RGB to/from display-space HSV using
 * the piecewise sRGB transfer function. Both domains are [0,1]; HDR values
 * are rejected, not clipped. Output is unchanged on failure. Alpha is not
 * a color-space component and remains caller-owned. */
henka_result henka_ui_hsv_to_linear_rgb(henka_vec3 hsv, henka_vec3* out_rgb);
henka_result henka_ui_linear_rgb_to_hsv(henka_vec3 rgb, henka_vec3* out_hsv);
/* Pointer-driven display-space HSV draft. x=hue (0..1), y=saturation,
 * z=value (0..1). The two nonoverlapping areas have separate stable IDs;
 * drag capture persists outside the area until release. Caller owns the
 * draft and any alpha, keyboard/numeric entry, or material transaction.
 * Invalid input or failure preserves draft, capture and queued geometry. */
henka_result henka_ui_hsv_picker(
    henka_ui_context* context, const char* sv_id, const char* hue_id,
    henka_ui_rect sv_bounds, henka_ui_rect hue_bounds,
    henka_vec3* hsv, bool* out_changed);
henka_result henka_ui_overlay_line(henka_ui_context* context, henka_vec2 start, henka_vec2 end, float thickness, henka_vec4 color);
henka_result henka_ui_overlay_triangle(
    henka_ui_context* context,
    henka_vec2 first,
    henka_vec2 second,
    henka_vec2 third,
    henka_vec4 color);
henka_result henka_ui_overlay_disc(henka_ui_context* context, henka_vec2 center, float radius, henka_vec4 color);
henka_result henka_ui_overlay_circle(henka_ui_context* context, henka_vec2 center, float radius, float thickness, henka_vec4 color);
henka_result henka_ui_overlay_polyline(
    henka_ui_context* context,
    const henka_vec2* points,
    size_t point_count,
    float thickness,
    henka_vec4 color);
henka_result henka_ui_panel_with_border_mask(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* title,
    unsigned int border_mask);
henka_result henka_ui_panel(henka_ui_context* context, henka_ui_rect bounds, const char* title);
henka_result henka_ui_viewport_frame_with_border_mask(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* title,
    unsigned int border_mask);
henka_result henka_ui_viewport_frame(henka_ui_context* context, henka_ui_rect bounds, const char* title);
henka_result henka_ui_heading(henka_ui_context* context, float x, float y, float scale, const char* text);
henka_result henka_ui_label(henka_ui_context* context, float x, float y, float scale, const char* text);
henka_result henka_ui_label_colored(
    henka_ui_context* context,
    float x,
    float y,
    float scale,
    const char* text,
    henka_ui_semantic_color color);
henka_result henka_ui_value_row(henka_ui_context* context, henka_ui_rect bounds, const char* label, const char* value);
henka_result henka_ui_value_row_colored(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* label,
    const char* value,
    henka_ui_semantic_color label_color,
    henka_ui_semantic_color value_color);
henka_result henka_ui_overlay_hint(henka_ui_context* context, henka_ui_rect bounds, const char* primary_text, const char* secondary_text);
/* Measured read-only value overlay: every supplied label and value fits at
 * the existing font scale, or the entire overlay is rolled back without
 * disturbing earlier draw commands. Never enrolls an input control. */
typedef struct henka_ui_overlay_value
{
    const char* label;
    const char* value;
} henka_ui_overlay_value;
henka_result henka_ui_overlay_values(henka_ui_context* context,henka_ui_rect available,
    const henka_ui_overlay_value* values,size_t count);
/* Optional logical width reserve for known future values. The current labels
 * and values remain authoritative. If the reserve cannot fit, retry the
 * existing measured layout without hiding, truncating or shrinking text. */
henka_result henka_ui_overlay_values_with_reserve(henka_ui_context* context,
    henka_ui_rect available,const henka_ui_overlay_value* values,size_t count,
    float minimum_value_width);
bool henka_ui_button(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label);
bool henka_ui_primary_button(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label);
/* Same pointer and drawing contract as a button, with explicit enrollment
 * in the current keyboard navigation inventory. Enter activates only focus. */
bool henka_ui_navigation_button(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label);
bool henka_ui_selectable(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label, bool selected);
/* Same selection and pointer contract, plus opt-in keyboard enrollment. */
bool henka_ui_navigation_selectable(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label, bool selected);
/* Logical horizontal text inset consumed inside henka_ui_tab bounds.
 * Layout callers reserve this inset on both sides of measured text. */
#define HENKA_UI_TAB_TEXT_HORIZONTAL_PADDING 10.0f
/* Logical horizontal text insets consumed inside shared button bounds. */
#define HENKA_UI_BUTTON_TEXT_HORIZONTAL_PADDING 10.0f
#define HENKA_UI_PRIMARY_BUTTON_TEXT_HORIZONTAL_PADDING 11.0f
/* Text fields retain their independent inset while button sizing is shared. */
#define HENKA_UI_TEXT_FIELD_HORIZONTAL_PADDING 8.0f

bool henka_ui_tab(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label, bool selected);
/*
 * Draw a compact exclusive-choice control as one bounded segmented row.
 *
 * `id` is a stable caller-owned prefix. The control derives one stable child
 * ID per option without retaining caller memory.
 *
 * Selection changes only after the complete control draws successfully.
 *
 * `*selected_index == option_count` is a valid "no segment selected" state.
 * This supports one exclusive logical choice presented across multiple
 * segmented rows. Values greater than option_count are rejected.
 *
 * `out_changed` is initialized to false on every valid or rejected call.
 */
henka_result henka_ui_segmented_select(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* const* labels,
    size_t option_count,
    size_t* selected_index,
    bool* out_changed);
bool henka_ui_toggle(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label, bool* value);
henka_result henka_ui_status_chip(henka_ui_context* context, henka_ui_rect bounds, const char* label, bool warning);

#endif
