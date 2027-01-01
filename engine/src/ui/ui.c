#include <henka/ui.h>
#include <henka/ui_dialogue.h>

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <henka/core.h>
#include <henka/memory.h>

#include "../core/checked.h"
#include "ui_internal.h"

typedef struct henka_ui_glyph
{
    char character;
    unsigned char rows[7];
} henka_ui_glyph;

#define HENKA_UI_MAX_ID_BYTES ((size_t)255U)
#define HENKA_UI_OVERLAY_DISC_SAMPLES ((size_t)64U)

static bool henka_ui_float_is_finite(float value)
{
    return isfinite(value) != 0;
}

static bool henka_ui_vec2_is_finite(henka_vec2 value)
{
    return henka_ui_float_is_finite(value.x) && henka_ui_float_is_finite(value.y);
}

static bool henka_ui_vec4_is_finite(henka_vec4 value)
{
    return henka_ui_float_is_finite(value.x) &&
        henka_ui_float_is_finite(value.y) &&
        henka_ui_float_is_finite(value.z) &&
        henka_ui_float_is_finite(value.w);
}

static bool henka_ui_rect_is_finite(henka_ui_rect rect)
{
    return henka_ui_float_is_finite(rect.x) &&
        henka_ui_float_is_finite(rect.y) &&
        henka_ui_float_is_finite(rect.width) &&
        henka_ui_float_is_finite(rect.height) &&
        henka_ui_float_is_finite(rect.x + rect.width) &&
        henka_ui_float_is_finite(rect.y + rect.height);
}

static void henka_ui_clear_active_id(henka_ui_context* context)
{
    if (context == NULL)
    {
        return;
    }

    context->active_id_set = false;
    context->active_id[0] = '\0';
}

static bool henka_ui_set_active_id(henka_ui_context* context, const char* id)
{
    size_t length;

    if (context == NULL ||
        !henka_checked_c_string_length(id, HENKA_UI_MAX_ID_BYTES, &length))
    {
        return false;
    }

    memcpy(context->active_id, id, length + 1U);
    context->active_id_set = true;
    return true;
}

static bool henka_ui_active_id_equals(const henka_ui_context* context, const char* id)
{
    size_t length;

    if (context == NULL || !context->active_id_set ||
        !henka_checked_c_string_length(id, HENKA_UI_MAX_ID_BYTES, &length))
    {
        return false;
    }

    return strcmp(context->active_id, id) == 0;
}

static void henka_ui_clear_focused_text_id(henka_ui_context* context)
{
    if (context == NULL)
    {
        return;
    }
    context->focused_text_id_set = false;
    context->focused_text_id[0] = '\0';
}

static bool henka_ui_set_focused_text_id(henka_ui_context* context, const char* id)
{
    size_t length;

    if (context == NULL ||
        !henka_checked_c_string_length(id, HENKA_UI_MAX_ID_BYTES, &length))
    {
        return false;
    }
    memcpy(context->focused_text_id, id, length + 1U);
    context->focused_text_id_set = true;
    return true;
}

static bool henka_ui_focused_text_id_equals(const henka_ui_context* context, const char* id)
{
    size_t length;

    if (context == NULL || !context->focused_text_id_set ||
        !henka_checked_c_string_length(id, HENKA_UI_MAX_ID_BYTES, &length))
    {
        return false;
    }
    return strcmp(context->focused_text_id, id) == 0;
}

static bool henka_ui_register_navigation_id(
    henka_ui_context* context,
    const char* id)
{
    size_t index;
    size_t length;
    size_t required_capacity;
    size_t new_capacity;
    size_t allocation_size;
    char (*ids)[256];

    if (context != NULL && !context->navigation_enrollment_enabled)
    {
        return true;
    }
    if (context == NULL ||
        !henka_checked_c_string_length(
            id,
            HENKA_UI_MAX_ID_BYTES,
            &length) ||
        length == 0U)
    {
        return false;
    }

    for (index = 0U;
         index < context->navigation_id_count;
         ++index)
    {
        if (strcmp(context->navigation_ids[index], id) == 0)
        {
            return false;
        }
    }

    /* Navigation inventory follows actual drawn controls, rather than the
     * former fixed 256-row array. Share the existing draw resource ceiling. */
    if (!henka_checked_size_add(context->navigation_id_count, 1U, &required_capacity) ||
        !henka_checked_capacity(context->navigation_id_capacity,
            required_capacity, 32U, HENKA_UI_MAX_DRAW_ITEMS, &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*ids), &allocation_size))
    {
        return false;
    }
    if (new_capacity != context->navigation_id_capacity)
    {
        ids = henka_realloc(context->navigation_ids, allocation_size);
        if (ids == NULL)
        {
            return false;
        }
        context->navigation_ids = ids;
        context->navigation_id_capacity = new_capacity;
    }

    memcpy(
        context->navigation_ids[context->navigation_id_count],
        id,
        length + 1U);
    context->navigation_id_count += 1U;
    return true;
}

static void henka_ui_clear_focused_navigation_id(
    henka_ui_context* context)
{
    if (context == NULL)
    {
        return;
    }

    context->focused_navigation_id_set = false;
    context->focused_navigation_id[0] = '\0';
}

static bool henka_ui_set_focused_navigation_id(
    henka_ui_context* context,
    const char* id)
{
    size_t length;

    if (context == NULL ||
        !henka_checked_c_string_length(
            id,
            HENKA_UI_MAX_ID_BYTES,
            &length) ||
        length == 0U)
    {
        return false;
    }

    memcpy(
        context->focused_navigation_id,
        id,
        length + 1U);
    context->focused_navigation_id_set = true;
    return true;
}

static bool henka_ui_focused_navigation_id_equals(
    const henka_ui_context* context,
    const char* id)
{
    size_t length;

    if (context == NULL ||
        !context->navigation_enrollment_enabled ||
        !context->focused_navigation_id_set ||
        !henka_checked_c_string_length(
            id,
            HENKA_UI_MAX_ID_BYTES,
            &length) ||
        length == 0U)
    {
        return false;
    }

    return strcmp(context->focused_navigation_id, id) == 0;
}

static bool henka_ui_navigation_focus_from_pointer(
    henka_ui_context* context, const char* id)
{
    return !context->navigation_enrollment_enabled ||
        henka_ui_set_focused_navigation_id(context, id);
}

static bool henka_ui_navigation_enter_activates(
    const henka_ui_context* context, bool focused)
{
    return focused && context->navigation_enter_pressed &&
        !context->navigation_up_pressed && !context->navigation_down_pressed &&
        !context->navigation_left_pressed && !context->navigation_right_pressed &&
        !context->mouse_left_pressed && !context->mouse_left_down &&
        !context->mouse_left_released &&
        (context->consumed_navigation_mask & HENKA_UI_NAVIGATION_ENTER) == 0U;
}

static bool henka_ui_find_focused_navigation_index(
    const henka_ui_context* context,
    size_t* out_index)
{
    size_t index;

    if (out_index != NULL)
    {
        *out_index = 0U;
    }

    if (context == NULL ||
        out_index == NULL ||
        !context->focused_navigation_id_set)
    {
        return false;
    }

    for (index = 0U;
         index < context->navigation_id_count;
         ++index)
    {
        if (strcmp(
                context->navigation_ids[index],
                context->focused_navigation_id) == 0)
        {
            *out_index = index;
            return true;
        }
    }

    return false;
}

static void henka_ui_finalize_navigation(
    henka_ui_context* context)
{
    size_t focused_index;
    bool has_focus;

    if (context == NULL)
    {
        return;
    }
    if (context->navigation_id_count == 0U)
    {
        henka_ui_clear_focused_navigation_id(context);
        return;
    }

    has_focus = henka_ui_find_focused_navigation_index(
        context,
        &focused_index);
    if (!has_focus && context->focused_navigation_id_set)
    {
        henka_ui_clear_focused_navigation_id(context);
    }

    if (context->navigation_up_pressed)
    {
        context->consumed_navigation_mask |=
            HENKA_UI_NAVIGATION_UP;
        if (!has_focus)
        {
            focused_index = context->navigation_id_count - 1U;
            has_focus = true;
            (void)henka_ui_set_focused_navigation_id(
                context,
                context->navigation_ids[focused_index]);
        }
        else if (focused_index > 0U || context->navigation_wrap)
        {
            focused_index = focused_index > 0U
                ? focused_index - 1U : context->navigation_id_count - 1U;
            (void)henka_ui_set_focused_navigation_id(
                context,
                context->navigation_ids[focused_index]);
        }
    }

    if (context->navigation_down_pressed)
    {
        context->consumed_navigation_mask |=
            HENKA_UI_NAVIGATION_DOWN;
        if (!has_focus)
        {
            focused_index = 0U;
            has_focus = true;
            (void)henka_ui_set_focused_navigation_id(
                context,
                context->navigation_ids[focused_index]);
        }
        else if (focused_index + 1U < context->navigation_id_count ||
                 context->navigation_wrap)
        {
            focused_index = focused_index + 1U < context->navigation_id_count
                ? focused_index + 1U : 0U;
            (void)henka_ui_set_focused_navigation_id(
                context,
                context->navigation_ids[focused_index]);
        }
    }
}
static const henka_ui_glyph g_ui_glyphs[] =
{
    { ' ', {0, 0, 0, 0, 0, 0, 0} },
    { '.', {0, 0, 0, 0, 0, 0x0C, 0x0C} },
    { ':', {0, 0x0C, 0x0C, 0, 0x0C, 0x0C, 0} },
    { '-', {0, 0, 0, 0x1E, 0, 0, 0} },
    { '_', {0, 0, 0, 0, 0, 0, 0x1F} },
    { '/', {0x01, 0x02, 0x04, 0x08, 0x10, 0, 0} },
    { '\\', {0x10, 0x08, 0x04, 0x02, 0x01, 0, 0} },
    { '(', {0x06, 0x08, 0x10, 0x10, 0x10, 0x08, 0x06} },
    { ')', {0x0C, 0x02, 0x01, 0x01, 0x01, 0x02, 0x0C} },
    { '0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E} },
    { '1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E} },
    { '2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F} },
    { '3', {0x1E, 0x01, 0x01, 0x06, 0x01, 0x01, 0x1E} },
    { '4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02} },
    { '5', {0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x1E} },
    { '6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E} },
    { '7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08} },
    { '8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E} },
    { '9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C} },
    { 'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11} },
    { 'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E} },
    { 'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E} },
    { 'D', {0x1E, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1E} },
    { 'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F} },
    { 'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10} },
    { 'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F} },
    { 'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11} },
    { 'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E} },
    { 'J', {0x1F, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C} },
    { 'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11} },
    { 'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F} },
    { 'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11} },
    { 'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11} },
    { 'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E} },
    { 'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10} },
    { 'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D} },
    { 'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11} },
    { 'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E} },
    { 'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04} },
    { 'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E} },
    { 'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04} },
    { 'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A} },
    { 'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11} },
    { 'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04} },
    { 'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F} },
    { 'a', {0, 0, 0x0E, 0x01, 0x0F, 0x11, 0x0F} },
    { 'b', {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E} },
    { 'c', {0, 0, 0x0E, 0x10, 0x10, 0x11, 0x0E} },
    { 'd', {0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F} },
    { 'e', {0, 0, 0x0E, 0x11, 0x1F, 0x10, 0x0E} },
    { 'f', {0x06, 0x08, 0x1E, 0x08, 0x08, 0x08, 0x08} },
    { 'g', {0, 0, 0x0F, 0x11, 0x0F, 0x01, 0x0E} },
    { 'h', {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11} },
    { 'i', {0x04, 0, 0x0C, 0x04, 0x04, 0x04, 0x0E} },
    { 'j', {0x02, 0, 0x06, 0x02, 0x02, 0x12, 0x0C} },
    { 'k', {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12} },
    { 'l', {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E} },
    { 'm', {0, 0, 0x1A, 0x15, 0x15, 0x15, 0x15} },
    { 'n', {0, 0, 0x1E, 0x11, 0x11, 0x11, 0x11} },
    { 'o', {0, 0, 0x0E, 0x11, 0x11, 0x11, 0x0E} },
    { 'p', {0, 0, 0x1E, 0x11, 0x1E, 0x10, 0x10} },
    { 'q', {0, 0, 0x0F, 0x11, 0x0F, 0x01, 0x01} },
    { 'r', {0, 0, 0x16, 0x19, 0x10, 0x10, 0x10} },
    { 's', {0, 0, 0x0F, 0x10, 0x0E, 0x01, 0x1E} },
    { 't', {0x08, 0x08, 0x1E, 0x08, 0x08, 0x09, 0x06} },
    { 'u', {0, 0, 0x11, 0x11, 0x11, 0x13, 0x0D} },
    { 'v', {0, 0, 0x11, 0x11, 0x11, 0x0A, 0x04} },
    { 'w', {0, 0, 0x11, 0x11, 0x15, 0x15, 0x0A} },
    { 'x', {0, 0, 0x11, 0x0A, 0x04, 0x0A, 0x11} },
    { 'y', {0, 0, 0x11, 0x11, 0x0F, 0x01, 0x0E} },
    { 'z', {0, 0, 0x1F, 0x02, 0x04, 0x08, 0x1F} },
    { ',', {0, 0, 0, 0, 0, 0x04, 0x08} },
    { '+', {0, 0x04, 0x04, 0x1F, 0x04, 0x04, 0} },
    { '=', {0, 0, 0x1F, 0, 0x1F, 0, 0} },
    { '!', {0x04, 0x04, 0x04, 0x04, 0x04, 0, 0x04} },
    { '?', {0x0E, 0x11, 0x01, 0x02, 0x04, 0, 0x04} }
};

typedef struct henka_ui_palette
{
    henka_vec4 panel_fill;
    henka_vec4 panel_header_fill;
    henka_vec4 panel_border;
    henka_vec4 panel_separator;
    henka_vec4 text_color;
    henka_vec4 heading_color;
    henka_vec4 button_fill;
    henka_vec4 button_hover;
    henka_vec4 button_active;
    henka_vec4 primary_fill;
    henka_vec4 primary_hover;
    henka_vec4 primary_active;
    henka_vec4 tab_fill;
    henka_vec4 tab_hover;
    henka_vec4 tab_active;
    henka_vec4 selected_fill;
    henka_vec4 selected_hover;
    henka_vec4 toggle_on;
    henka_vec4 toggle_off;
    henka_vec4 value_fill;
    henka_vec4 row_fill;
    henka_vec4 status_fill;
    henka_vec4 status_warning_fill;
    henka_vec4 muted_text_color;
    henka_vec4 hint_fill;
    henka_vec4 hint_border;
} henka_ui_palette;

static const henka_ui_palette g_ui_light_palette =
{
    {0.882f, 0.894f, 0.906f, 0.985f},
    {0.800f, 0.824f, 0.843f, 0.995f},
    {0.663f, 0.694f, 0.722f, 1.000f},
    {0.753f, 0.776f, 0.796f, 1.000f},
    {0.145f, 0.169f, 0.188f, 1.000f},
    {0.200f, 0.294f, 0.357f, 1.000f},
    {0.933f, 0.941f, 0.949f, 0.995f},
    {0.886f, 0.910f, 0.925f, 1.000f},
    {0.835f, 0.894f, 0.929f, 1.000f},
    {0.784f, 0.863f, 0.914f, 1.000f},
    {0.718f, 0.824f, 0.890f, 1.000f},
    {0.663f, 0.784f, 0.863f, 1.000f},
    {0.847f, 0.867f, 0.882f, 1.000f},
    {0.804f, 0.851f, 0.882f, 1.000f},
    {0.784f, 0.863f, 0.914f, 1.000f},
    {0.784f, 0.863f, 0.914f, 1.000f},
    {0.718f, 0.824f, 0.890f, 1.000f},
    {0.184f, 0.443f, 0.592f, 1.000f},
    {0.714f, 0.741f, 0.765f, 1.000f},
    {0.953f, 0.957f, 0.961f, 1.000f},
    {0.910f, 0.922f, 0.929f, 0.995f},
    {0.847f, 0.925f, 0.867f, 1.000f},
    {0.949f, 0.890f, 0.722f, 1.000f},
    {0.373f, 0.412f, 0.447f, 1.000f},
    {0.961f, 0.969f, 0.976f, 0.980f},
    {0.663f, 0.694f, 0.722f, 1.000f}
};

static const henka_ui_palette g_ui_dark_palette =
{
    {0.075f, 0.078f, 0.083f, 1.000f},
    {0.095f, 0.100f, 0.108f, 1.000f},
    {0.180f, 0.188f, 0.205f, 1.000f},
    {0.125f, 0.132f, 0.145f, 1.000f},
    {0.900f, 0.915f, 0.930f, 1.000f},
    {0.825f, 0.860f, 0.895f, 1.000f},
    {0.112f, 0.118f, 0.128f, 1.000f},
    {0.158f, 0.168f, 0.183f, 1.000f},
    {0.175f, 0.205f, 0.235f, 1.000f},
    {0.105f, 0.285f, 0.390f, 1.000f},
    {0.135f, 0.350f, 0.470f, 1.000f},
    {0.085f, 0.235f, 0.325f, 1.000f},
    {0.092f, 0.098f, 0.108f, 1.000f},
    {0.140f, 0.153f, 0.170f, 1.000f},
    {0.120f, 0.300f, 0.405f, 1.000f},
    {0.105f, 0.255f, 0.345f, 1.000f},
    {0.135f, 0.315f, 0.420f, 1.000f},
    {0.170f, 0.520f, 0.355f, 1.000f},
    {0.215f, 0.225f, 0.240f, 1.000f},
    {0.088f, 0.093f, 0.102f, 1.000f},
    {0.083f, 0.088f, 0.097f, 1.000f},
    {0.110f, 0.330f, 0.235f, 1.000f},
    {0.480f, 0.305f, 0.115f, 1.000f},
    {0.555f, 0.585f, 0.620f, 1.000f},
    {0.060f, 0.063f, 0.070f, 0.980f},
    {0.190f, 0.205f, 0.225f, 0.980f}
};

static const henka_ui_palette* henka_ui_palette_for(
    const henka_ui_context* context)
{
    if (context != NULL &&
        context->theme == HENKA_UI_THEME_DARK)
    {
        return &g_ui_dark_palette;
    }

    return &g_ui_light_palette;
}

#define g_ui_panel_fill (henka_ui_palette_for(context)->panel_fill)
#define g_ui_panel_header_fill (henka_ui_palette_for(context)->panel_header_fill)
#define g_ui_panel_border (henka_ui_palette_for(context)->panel_border)
#define g_ui_panel_separator (henka_ui_palette_for(context)->panel_separator)
#define g_ui_text_color (henka_ui_palette_for(context)->text_color)
#define g_ui_heading_color (henka_ui_palette_for(context)->heading_color)
#define g_ui_button_fill (henka_ui_palette_for(context)->button_fill)
#define g_ui_button_hover (henka_ui_palette_for(context)->button_hover)
#define g_ui_button_active (henka_ui_palette_for(context)->button_active)
#define g_ui_primary_fill (henka_ui_palette_for(context)->primary_fill)
#define g_ui_primary_hover (henka_ui_palette_for(context)->primary_hover)
#define g_ui_primary_active (henka_ui_palette_for(context)->primary_active)
#define g_ui_tab_fill (henka_ui_palette_for(context)->tab_fill)
#define g_ui_tab_hover (henka_ui_palette_for(context)->tab_hover)
#define g_ui_tab_active (henka_ui_palette_for(context)->tab_active)
#define g_ui_selected_fill (henka_ui_palette_for(context)->selected_fill)
#define g_ui_selected_hover (henka_ui_palette_for(context)->selected_hover)
#define g_ui_toggle_on (henka_ui_palette_for(context)->toggle_on)
#define g_ui_toggle_off (henka_ui_palette_for(context)->toggle_off)
#define g_ui_value_fill (henka_ui_palette_for(context)->value_fill)
#define g_ui_row_fill (henka_ui_palette_for(context)->row_fill)
#define g_ui_status_fill (henka_ui_palette_for(context)->status_fill)
#define g_ui_status_warning_fill (henka_ui_palette_for(context)->status_warning_fill)
#define g_ui_muted_text_color (henka_ui_palette_for(context)->muted_text_color)
#define g_ui_hint_fill (henka_ui_palette_for(context)->hint_fill)
#define g_ui_hint_border (henka_ui_palette_for(context)->hint_border)
static const henka_vec4 g_ui_semantic_info = {0.48f, 0.69f, 0.87f, 1.0f};
static const henka_vec4 g_ui_semantic_accent = {0.30f, 0.66f, 0.84f, 1.0f};
static const henka_vec4 g_ui_semantic_success = {0.37f, 0.78f, 0.51f, 1.0f};
static const henka_vec4 g_ui_semantic_warning = {0.92f, 0.75f, 0.28f, 1.0f};
static const henka_vec4 g_ui_semantic_orange = {0.92f, 0.49f, 0.22f, 1.0f};
static const henka_vec4 g_ui_semantic_danger = {0.88f, 0.34f, 0.38f, 1.0f};
static const henka_vec4 g_ui_semantic_disabled = {0.40f, 0.45f, 0.51f, 1.0f};

static henka_vec4 henka_ui_semantic_color_to_vec4(const henka_ui_context* context, henka_ui_semantic_color color)
{
    switch (color)
    {
        case HENKA_UI_COLOR_MUTED:
            return g_ui_muted_text_color;
        case HENKA_UI_COLOR_INFO:
            return g_ui_semantic_info;
        case HENKA_UI_COLOR_ACCENT:
            return g_ui_semantic_accent;
        case HENKA_UI_COLOR_SUCCESS:
            return g_ui_semantic_success;
        case HENKA_UI_COLOR_WARNING:
            return g_ui_semantic_warning;
        case HENKA_UI_COLOR_ORANGE:
            return g_ui_semantic_orange;
        case HENKA_UI_COLOR_DANGER:
            return g_ui_semantic_danger;
        case HENKA_UI_COLOR_DISABLED:
            return g_ui_semantic_disabled;
        case HENKA_UI_COLOR_NORMAL:
        default:
            return g_ui_text_color;
    }
}
static char henka_ui_normalize_character(char character)
{
    return character;
}

static const henka_ui_glyph* henka_ui_find_glyph(char character)
{
    size_t index;
    char normalized_character;

    normalized_character = henka_ui_normalize_character(character);
    for (index = 0U; index < sizeof(g_ui_glyphs) / sizeof(g_ui_glyphs[0]); ++index)
    {
        if (g_ui_glyphs[index].character == normalized_character)
        {
            return &g_ui_glyphs[index];
        }
    }

    for (index = 0U; index < sizeof(g_ui_glyphs) / sizeof(g_ui_glyphs[0]); ++index)
    {
        if (g_ui_glyphs[index].character == '?')
        {
            return &g_ui_glyphs[index];
        }
    }

    return NULL;
}

typedef struct henka_ui_draw_checkpoint
{
    size_t draw_rect_count;
    size_t draw_quad_count;
    size_t draw_line_count;
    size_t draw_triangle_count;
    size_t navigation_id_count;
    bool wants_mouse;
    bool active_id_set;
    char active_id[HENKA_UI_MAX_ID_BYTES + 1U];
    bool focused_navigation_id_set;
    char focused_navigation_id[HENKA_UI_MAX_ID_BYTES + 1U];
    unsigned int consumed_navigation_mask;
} henka_ui_draw_checkpoint;

static void henka_ui_capture_checkpoint(
    const henka_ui_context* context,
    henka_ui_draw_checkpoint* checkpoint)
{
    if (context == NULL || checkpoint == NULL)
    {
        return;
    }

    checkpoint->draw_rect_count = context->draw_rect_count;
    checkpoint->draw_quad_count = context->draw_quad_count;
    checkpoint->draw_line_count = context->draw_line_count;
    checkpoint->draw_triangle_count = context->draw_triangle_count;
    checkpoint->navigation_id_count = context->navigation_id_count;
    checkpoint->wants_mouse = context->wants_mouse;
    checkpoint->active_id_set = context->active_id_set;
    memcpy(checkpoint->active_id, context->active_id, sizeof(checkpoint->active_id));
    checkpoint->focused_navigation_id_set =
        context->focused_navigation_id_set;
    memcpy(
        checkpoint->focused_navigation_id,
        context->focused_navigation_id,
        sizeof(checkpoint->focused_navigation_id));
    checkpoint->consumed_navigation_mask =
        context->consumed_navigation_mask;
}

static void henka_ui_restore_checkpoint(
    henka_ui_context* context,
    const henka_ui_draw_checkpoint* checkpoint)
{
    if (context == NULL || checkpoint == NULL)
    {
        return;
    }

    context->draw_rect_count = checkpoint->draw_rect_count;
    context->draw_quad_count = checkpoint->draw_quad_count;
    context->draw_line_count = checkpoint->draw_line_count;
    context->draw_triangle_count = checkpoint->draw_triangle_count;
    context->navigation_id_count = checkpoint->navigation_id_count;
    context->wants_mouse = checkpoint->wants_mouse;
    context->active_id_set = checkpoint->active_id_set;
    memcpy(context->active_id, checkpoint->active_id, sizeof(context->active_id));
    context->focused_navigation_id_set =
        checkpoint->focused_navigation_id_set;
    memcpy(
        context->focused_navigation_id,
        checkpoint->focused_navigation_id,
        sizeof(context->focused_navigation_id));
    context->consumed_navigation_mask =
        checkpoint->consumed_navigation_mask;
}

static bool henka_ui_id_is_valid(const char* id)
{
    size_t length;
    return henka_checked_c_string_length(id, HENKA_UI_MAX_ID_BYTES, &length);
}

static size_t henka_ui_clamped_character_count(
    float width,
    float advance,
    size_t minimum,
    size_t maximum)
{
    double count;

    if (!henka_ui_float_is_finite(width) ||
        !henka_ui_float_is_finite(advance) ||
        width <= 0.0f ||
        advance <= 0.0f ||
        minimum > maximum)
    {
        return minimum <= maximum ? minimum : maximum;
    }

    count = (double)width / (double)advance;
    if (!isfinite(count) || count >= (double)maximum)
    {
        return maximum;
    }
    if (count <= (double)minimum)
    {
        return minimum;
    }

    return (size_t)count;
}

static henka_result henka_ui_ensure_rect_capacity(henka_ui_context* context, size_t additional_rects)
{
    size_t allocation_size;
    size_t minimum_capacity;
    size_t new_capacity;
    henka_ui_draw_rect* rects;

    if (context == NULL ||
        !henka_checked_size_add(context->draw_rect_count, additional_rects, &minimum_capacity) ||
        !henka_checked_capacity(
            context->draw_rect_capacity,
            minimum_capacity,
            128U,
            HENKA_UI_MAX_DRAW_ITEMS,
            &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*rects), &allocation_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (new_capacity == context->draw_rect_capacity)
    {
        return HENKA_SUCCESS;
    }

    rects = henka_realloc(context->draw_rects, allocation_size);
    if (rects == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    context->draw_rects = rects;
    context->draw_rect_capacity = new_capacity;
    return HENKA_SUCCESS;
}

henka_result henka_ui_context_reserve_draw_quads(
    henka_ui_context* context,
    size_t additional_quads)
{
    size_t allocation_size;
    size_t minimum_capacity;
    size_t new_capacity;
    henka_ui_draw_quad* quads;

    if (context == NULL ||
        !henka_checked_size_add(context->draw_quad_count, additional_quads, &minimum_capacity) ||
        !henka_checked_capacity(
            context->draw_quad_capacity,
            minimum_capacity,
            128U,
            HENKA_UI_MAX_DRAW_ITEMS,
            &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*quads), &allocation_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (new_capacity == context->draw_quad_capacity)
    {
        return HENKA_SUCCESS;
    }
    quads = (henka_ui_draw_quad*)henka_realloc(context->draw_quads, allocation_size);
    if (quads == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    context->draw_quads = quads;
    context->draw_quad_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_ui_ensure_line_capacity(henka_ui_context* context, size_t additional_lines)
{
    size_t allocation_size;
    size_t minimum_capacity;
    size_t new_capacity;
    henka_ui_draw_line* lines;

    if (context == NULL ||
        !henka_checked_size_add(context->draw_line_count, additional_lines, &minimum_capacity) ||
        !henka_checked_capacity(
            context->draw_line_capacity,
            minimum_capacity,
            128U,
            HENKA_UI_MAX_DRAW_ITEMS,
            &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*lines), &allocation_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (new_capacity == context->draw_line_capacity)
    {
        return HENKA_SUCCESS;
    }

    lines = henka_realloc(context->draw_lines, allocation_size);
    if (lines == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    context->draw_lines = lines;
    context->draw_line_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_ui_ensure_triangle_capacity(
    henka_ui_context* context,
    size_t additional_triangles)
{
    size_t allocation_size;
    size_t minimum_capacity;
    size_t new_capacity;
    henka_ui_draw_triangle* triangles;

    if (context == NULL ||
        !henka_checked_size_add(
            context->draw_triangle_count,
            additional_triangles,
            &minimum_capacity) ||
        !henka_checked_capacity(
            context->draw_triangle_capacity,
            minimum_capacity,
            128U,
            HENKA_UI_MAX_DRAW_ITEMS,
            &new_capacity) ||
        !henka_checked_size_multiply(
            new_capacity,
            sizeof(*triangles),
            &allocation_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (new_capacity == context->draw_triangle_capacity)
    {
        return HENKA_SUCCESS;
    }

    triangles = henka_realloc(context->draw_triangles, allocation_size);
    if (triangles == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    context->draw_triangles = triangles;
    context->draw_triangle_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_ui_push_rect(henka_ui_context* context, henka_ui_rect bounds, henka_vec4 color)
{
    henka_result result;

    if (context == NULL || !henka_ui_rect_is_finite(bounds) || !henka_ui_vec4_is_finite(color) ||
        bounds.width <= 0.0f || bounds.height <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_ui_ensure_rect_capacity(context, 1U);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_ui_context_reserve_draw_quads(context, 1U);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    context->draw_rects[context->draw_rect_count].bounds = bounds;
    context->draw_rects[context->draw_rect_count].color = color;
    context->draw_rect_count += 1U;
    context->draw_quads[context->draw_quad_count].kind = HENKA_UI_DRAW_QUAD_SOLID;
    context->draw_quads[context->draw_quad_count].bounds = bounds;
    context->draw_quads[context->draw_quad_count].color = color;
    context->draw_quads[context->draw_quad_count].payload.glyph.u0 = 0.0f;
    context->draw_quads[context->draw_quad_count].payload.glyph.v0 = 0.0f;
    context->draw_quads[context->draw_quad_count].payload.glyph.u1 = 0.0f;
    context->draw_quads[context->draw_quad_count].payload.glyph.v1 = 0.0f;
    context->draw_quad_count += 1U;
    return HENKA_SUCCESS;
}

static henka_result henka_ui_push_line(
    henka_ui_context* context,
    henka_vec2 start,
    henka_vec2 end,
    float thickness,
    henka_vec4 color)
{
    double delta_x;
    double delta_y;
    double length;
    henka_result result;

    if (context == NULL ||
        !henka_ui_vec2_is_finite(start) ||
        !henka_ui_vec2_is_finite(end) ||
        !henka_ui_float_is_finite(thickness) ||
        !henka_ui_vec4_is_finite(color) ||
        thickness <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    delta_x = (double)end.x - (double)start.x;
    delta_y = (double)end.y - (double)start.y;
    length = hypot(delta_x, delta_y);
    if (!isfinite(length))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_ui_ensure_line_capacity(context, 1U);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    context->draw_lines[context->draw_line_count].start = start;
    context->draw_lines[context->draw_line_count].end = end;
    context->draw_lines[context->draw_line_count].thickness = thickness;
    context->draw_lines[context->draw_line_count].color = color;
    context->draw_line_count += 1U;
    return HENKA_SUCCESS;
}

static henka_result henka_ui_push_triangle(
    henka_ui_context* context,
    henka_vec2 first,
    henka_vec2 second,
    henka_vec2 third,
    henka_vec4 color)
{
    const float area =
        (second.x - first.x) * (third.y - first.y) -
        (second.y - first.y) * (third.x - first.x);
    henka_result result;

    if (context == NULL ||
        !henka_ui_vec2_is_finite(first) ||
        !henka_ui_vec2_is_finite(second) ||
        !henka_ui_vec2_is_finite(third) ||
        !henka_ui_vec4_is_finite(color) ||
        !henka_ui_float_is_finite(area))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Degenerate projected faces are valid topology but have no visible
     * surface in this 2D overlay. Treat them as a no-op rather than allowing
     * malformed geometry to enter the renderer draw list. */
    if (fabsf(area) <= 0.0001f)
    {
        return HENKA_SUCCESS;
    }

    result = henka_ui_ensure_triangle_capacity(context, 1U);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    context->draw_triangles[context->draw_triangle_count].points[0] = first;
    context->draw_triangles[context->draw_triangle_count].points[1] = second;
    context->draw_triangles[context->draw_triangle_count].points[2] = third;
    context->draw_triangles[context->draw_triangle_count].color = color;
    context->draw_triangle_count += 1U;
    return HENKA_SUCCESS;
}

static henka_result henka_ui_push_masked_border(
    henka_ui_context* context,
    henka_ui_rect bounds,
    float thickness,
    henka_vec4 color,
    unsigned int border_mask)
{
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;

    if ((border_mask & ~(unsigned int)HENKA_UI_BORDER_ALL) != 0U ||
        context == NULL ||
        !henka_ui_rect_is_finite(bounds) ||
        !henka_ui_float_is_finite(thickness) ||
        !henka_ui_vec4_is_finite(color) ||
        bounds.width <= 0.0f ||
        bounds.height <= 0.0f ||
        thickness <= 0.0f ||
        thickness > bounds.width ||
        thickness > bounds.height)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);

    result = HENKA_SUCCESS;
    if ((border_mask & HENKA_UI_BORDER_TOP) != 0U)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){bounds.x, bounds.y, bounds.width, thickness},
            color);
    }
    if (result == HENKA_SUCCESS && (border_mask & HENKA_UI_BORDER_BOTTOM) != 0U)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){bounds.x, bounds.y + bounds.height - thickness, bounds.width, thickness},
            color);
    }
    if (result == HENKA_SUCCESS && (border_mask & HENKA_UI_BORDER_LEFT) != 0U)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){bounds.x, bounds.y, thickness, bounds.height},
            color);
    }
    if (result == HENKA_SUCCESS && (border_mask & HENKA_UI_BORDER_RIGHT) != 0U)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){bounds.x + bounds.width - thickness, bounds.y, thickness, bounds.height},
            color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
    }
    return result;
}

static henka_result henka_ui_push_border(
    henka_ui_context* context,
    henka_ui_rect bounds,
    float thickness,
    henka_vec4 color)
{
    return henka_ui_push_masked_border(
        context,
        bounds,
        thickness,
        color,
        HENKA_UI_BORDER_ALL);
}

static henka_result henka_ui_draw_text_raw(
    henka_ui_context* context,
    float x,
    float y,
    float scale,
    const char* text,
    henka_vec4 color)
{
    float cursor_x;
    float cursor_y;
    henka_ui_draw_checkpoint checkpoint;
    size_t index;
    size_t text_length;

    if (context == NULL || text == NULL ||
        !henka_ui_float_is_finite(x) || !henka_ui_float_is_finite(y) ||
        !henka_ui_float_is_finite(scale) || scale <= 0.0f || scale > HENKA_UI_MAX_SCALE ||
        !henka_ui_vec4_is_finite(color) ||
        !henka_checked_c_string_length(text, HENKA_UI_TEXT_MAX_BYTES, &text_length))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    cursor_x = x;
    cursor_y = y;

    for (index = 0U; index < text_length; ++index)
    {
        const henka_ui_glyph* glyph;
        int column;
        int row;

        if (text[index] == '\n')
        {
            const double next_y = (double)cursor_y + 8.0 * (double)scale;
            if (!isfinite(next_y) || next_y < -(double)FLT_MAX || next_y > (double)FLT_MAX)
            {
                henka_ui_restore_checkpoint(context, &checkpoint);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            cursor_x = x;
            cursor_y = (float)next_y;
            continue;
        }

        glyph = henka_ui_find_glyph(text[index]);
        if (glyph == NULL)
        {
            continue;
        }

        for (row = 0; row < 7; ++row)
        {
            for (column = 0; column < 5; ++column)
            {
                const unsigned char mask = (unsigned char)(1U << (4 - column));
                if ((glyph->rows[row] & mask) != 0U)
                {
                    henka_result result;
                    result = henka_ui_push_rect(
                        context,
                        (henka_ui_rect){
                            cursor_x + (float)column * scale,
                            cursor_y + (float)row * scale,
                            scale,
                            scale},
                        color);
                    if (result != HENKA_SUCCESS)
                    {
                        henka_ui_restore_checkpoint(context, &checkpoint);
                        return result;
                    }
                }
            }
        }

        {
            const double next_x = (double)cursor_x + 6.0 * (double)scale;
            if (!isfinite(next_x) || next_x < -(double)FLT_MAX || next_x > (double)FLT_MAX)
            {
                henka_ui_restore_checkpoint(context, &checkpoint);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            cursor_x = (float)next_x;
        }
    }

    return HENKA_SUCCESS;
}

static henka_result henka_ui_draw_text(
    henka_ui_context* context,
    float x,
    float y,
    float scale,
    const char* text,
    henka_vec4 color)
{
    if (context == NULL ||
        !henka_ui_float_is_finite(scale) ||
        scale <= 0.0f ||
        scale > HENKA_UI_MAX_SCALE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (context->font_profile != NULL)
    {
        return henka_ui_draw_font_text(context, x, y, scale, text, color);
    }

    return henka_ui_draw_text_raw(
        context,
        x,
        y,
        scale,
        text,
        color);
}

/* Tooltip paint is deferred to the end of this frame, so lower-priority
 * labels cannot overwrite it. Its geometry never intersects the anchor;
 * it registers no pointer/focus targets and disappears when hover leaves. */
void henka_ui_queue_hover_tooltip(
    henka_ui_context* context, henka_ui_rect anchor, const char* text)
{
    size_t length = 0U;
    if (context == NULL || !context->frame_active || !context->visible ||
        context->mouse_left_down || context->mouse_left_pressed ||
        !henka_ui_rect_is_finite(anchor) ||
        !henka_ui_rect_contains(anchor, context->mouse_position) ||
        !henka_checked_c_string_length(text, HENKA_UI_TEXT_MAX_BYTES, &length) ||
        length == 0U)
        return;
    memcpy(context->hover_tooltip, text, length + 1U);
    context->hover_tooltip_anchor = anchor;
}

static void henka_ui_flush_hover_tooltip(henka_ui_context* context)
{
    const float spacing = 4.0f;
    const float padding = 8.0f;
    const henka_ui_rect anchor = context->hover_tooltip_anchor;
    henka_vec2 logical_frame = {0};
    float right, bottom;
    if (!context->visible || context->hover_tooltip[0] == '\0' ||
        henka_ui_context_framebuffer_to_logical(context,
            (henka_vec2){(float)context->framebuffer_width,
                         (float)context->framebuffer_height}, &logical_frame) != HENKA_SUCCESS)
        return;
    right = logical_frame.x - spacing;
    bottom = logical_frame.y - spacing;
    const henka_ui_rect regions[] = {
        {anchor.x + anchor.width + spacing, spacing,
         right - anchor.x - anchor.width - spacing, bottom - spacing},
        {spacing, spacing, anchor.x - 2.0f * spacing, bottom - spacing},
        {spacing, anchor.y + anchor.height + spacing,
         right - spacing, bottom - anchor.y - anchor.height - spacing},
        {spacing, spacing, right - spacing, anchor.y - 2.0f * spacing}};
    henka_ui_rect fit = {0};
    char wrapped[HENKA_UI_TEXT_MAX_BYTES + 1U];
    char chosen[HENKA_UI_TEXT_MAX_BYTES + 1U];
    int full_width = 0, full_height = 0;
    bool placed = false;
    size_t i;
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;
    if (!henka_ui_rect_contains(anchor, context->mouse_position) ||
        henka_ui_measure_text_for_context(context, context->hover_tooltip,
            1.0f, &full_width, &full_height) != HENKA_SUCCESS)
        return;
    for (i = 0U; i < sizeof(regions) / sizeof(regions[0]); ++i)
    {
        const henka_ui_rect room = regions[i];
        size_t lines = 1U;
        int width = full_width, height = full_height;
        const char* candidate = context->hover_tooltip;
        if (room.width <= 2.0f * padding || room.height <= 2.0f * padding)
            continue;
        if ((float)width > room.width - 2.0f * padding)
        {
            if (henka_ui_wrap_text(context, candidate, room.width - 2.0f * padding,
                    wrapped, sizeof(wrapped), &lines) != HENKA_SUCCESS ||
                henka_ui_measure_text_for_context(context, wrapped,
                    1.0f, &width, &height) != HENKA_SUCCESS)
                continue;
            candidate = wrapped;
        }
        if ((float)width + 2.0f * padding > room.width ||
            (float)height + 2.0f * padding > room.height)
            continue;
        fit.width = (float)width + 2.0f * padding;
        fit.height = (float)height + 2.0f * padding;
        fit.x = i == 0U ? room.x : i == 1U ? room.x + room.width - fit.width :
            fmaxf(room.x, fminf(anchor.x, room.x + room.width - fit.width));
        fit.y = i == 2U ? room.y : i == 3U ? room.y + room.height - fit.height :
            fmaxf(room.y, fminf(anchor.y, room.y + room.height - fit.height));
        memcpy(chosen, candidate, strlen(candidate) + 1U);
        /* Prefer a readable side placement (even wrapped) to covering the
         * controls and state text directly above or below the anchor. */
        placed = true;
        break;
    }
    if (!placed) return; /* No readable, non-overlapping space. */
    henka_ui_capture_checkpoint(context, &checkpoint);
    result = henka_ui_push_rect(context, fit, g_ui_hint_fill);
    if (result == HENKA_SUCCESS)
        result = henka_ui_push_border(context, fit, 1.0f, g_ui_hint_border);
    if (result == HENKA_SUCCESS)
        result = henka_ui_draw_text(context, fit.x + padding, fit.y + padding,
            1.0f, chosen, g_ui_text_color);
    if (result != HENKA_SUCCESS) henka_ui_restore_checkpoint(context, &checkpoint);
}

static bool henka_ui_control_is_hot(henka_ui_context* context, henka_ui_rect bounds)
{
    if (context == NULL || !context->visible)
    {
        return false;
    }

    if (henka_ui_rect_contains(bounds, context->mouse_position))
    {
        context->wants_mouse = true;
        return true;
    }

    return false;
}

static void henka_ui_copy_fit_text_bitmap_fallback(
    const char* source,
    char* buffer,
    size_t buffer_size,
    size_t max_characters)
{
    size_t length;

    if (buffer == NULL || buffer_size == 0U)
    {
        return;
    }

    if (source == NULL)
    {
        buffer[0] = '\0';
        return;
    }

    if (!henka_checked_c_string_length(source, HENKA_UI_TEXT_MAX_BYTES, &length))
    {
        buffer[0] = '\0';
        return;
    }

    if (length <= max_characters || max_characters < 4U)
    {
        snprintf(buffer, buffer_size, "%s", source);
        return;
    }

    snprintf(buffer, buffer_size, "%.*s...", (int)(max_characters - 3U), source);
}

static void henka_ui_copy_fit_multiline_text_bitmap_fallback(
    const char* source,
    char* buffer,
    size_t buffer_size,
    size_t max_columns,
    size_t max_lines)
{
    size_t source_length;
    size_t source_index;
    size_t destination_index;
    size_t line_start;
    size_t line_count;
    size_t column_count;
    bool truncated;

    if (buffer == NULL || buffer_size == 0U)
    {
        return;
    }
    buffer[0] = '\0';
    if (source == NULL || max_columns == 0U || max_lines == 0U ||
        !henka_checked_c_string_length(
            source,
            HENKA_UI_TEXT_MAX_BYTES,
            &source_length))
    {
        return;
    }

    if (max_columns > buffer_size - 1U)
    {
        max_columns = buffer_size - 1U;
    }
    if (max_lines > buffer_size)
    {
        max_lines = buffer_size;
    }

    source_index = 0U;
    destination_index = 0U;
    line_start = 0U;
    line_count = 1U;
    column_count = 0U;
    truncated = false;
    while (source_index < source_length)
    {
        const char character = source[source_index];
        if (character == '\n')
        {
            if (line_count >= max_lines ||
                destination_index >= buffer_size - 1U)
            {
                truncated = true;
                break;
            }
            buffer[destination_index++] = '\n';
            ++line_count;
            line_start = destination_index;
            column_count = 0U;
            ++source_index;
            continue;
        }
        if (column_count >= max_columns ||
            destination_index >= buffer_size - 1U)
        {
            truncated = true;
            break;
        }
        buffer[destination_index++] = character;
        ++column_count;
        ++source_index;
    }

    if (truncated)
    {
        size_t ellipsis_count = max_columns < 3U ? max_columns : 3U;
        while ((column_count + ellipsis_count > max_columns ||
                destination_index + ellipsis_count > buffer_size - 1U) &&
               destination_index > line_start)
        {
            --destination_index;
            --column_count;
        }
        while (ellipsis_count > 0U &&
               destination_index + ellipsis_count > buffer_size - 1U)
        {
            --ellipsis_count;
        }
        while (ellipsis_count > 0U)
        {
            buffer[destination_index++] = '.';
            --ellipsis_count;
        }
    }
    buffer[destination_index] = '\0';
}

static henka_result henka_ui_draw_fit_text(
    henka_ui_context* context,
    henka_ui_rect bounds,
    float padding_x,
    float y,
    float scale,
    const char* text,
    henka_vec4 color)
{
    double available_width;
    char buffer[96];
    float effective_scale;
    size_t max_characters;

    if (context == NULL || text == NULL || !henka_ui_rect_is_finite(bounds) ||
        !henka_ui_float_is_finite(padding_x) || !henka_ui_float_is_finite(y) ||
        !henka_ui_float_is_finite(scale) || scale <= 0.0f || scale > HENKA_UI_MAX_SCALE ||
        bounds.width <= 0.0f || bounds.height <= 0.0f || !henka_ui_vec4_is_finite(color))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    available_width = (double)bounds.width - (double)padding_x * 2.0;
    if (!isfinite(available_width) ||
        available_width <= 0.0 ||
        available_width > (double)FLT_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (context->font_profile != NULL)
    {
        return henka_ui_draw_font_text_limited(
            context,
            bounds.x + padding_x,
            y,
            scale,
            text,
            color,
            (float)available_width,
            1U);
    }

    /* This character-cell fit is retained only for the explicit bitmap fallback. */
    effective_scale = scale;
    max_characters = henka_ui_clamped_character_count(
        (float)available_width,
        6.0f * effective_scale,
        4U,
        sizeof(buffer) - 1U);
    henka_ui_copy_fit_text_bitmap_fallback(text, buffer, sizeof(buffer), max_characters);
    return henka_ui_draw_text_raw(
        context,
        bounds.x + padding_x,
        y,
        effective_scale,
        buffer,
        color);
}

static henka_result henka_ui_draw_fit_text_centered(
    henka_ui_context* context,
    henka_ui_rect bounds,
    float padding_x,
    float scale,
    const char* text,
    henka_vec4 color)
{
    double available_width;
    int measured_width = 0;
    int measured_height = 0;
    float center_y;
    float text_y;
    henka_result result;

    if (context == NULL || text == NULL || !henka_ui_rect_is_finite(bounds) ||
        !henka_ui_float_is_finite(padding_x) || !henka_ui_float_is_finite(scale) ||
        scale <= 0.0f || scale > HENKA_UI_MAX_SCALE ||
        bounds.width <= 0.0f || bounds.height <= 0.0f ||
        !henka_ui_vec4_is_finite(color))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    available_width = (double)bounds.width - (double)padding_x * 2.0;
    center_y = bounds.y + bounds.height * 0.5f;
    if (!isfinite(available_width) || available_width <= 0.0 ||
        available_width > (double)FLT_MAX || !henka_ui_float_is_finite(center_y))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (context->font_profile != NULL)
    {
        return henka_ui_draw_font_text_centered_limited(
            context,
            bounds.x + padding_x,
            center_y,
            scale,
            text,
            color,
            (float)available_width,
            1U);
    }

    result = henka_ui_measure_text_for_context(
        context,
        text,
        scale,
        &measured_width,
        &measured_height);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (measured_height <= 0)
    {
        return HENKA_ERROR_ASSET_SOURCE;
    }

    text_y = bounds.y + (bounds.height - (float)measured_height) * 0.5f;
    if (!henka_ui_float_is_finite(text_y))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    return henka_ui_draw_fit_text(
        context,
        bounds,
        padding_x,
        text_y,
        scale,
        text,
        color);
}

henka_result henka_ui_draw_fit_semantic_text_centered(
    henka_ui_context* context,
    henka_ui_rect bounds,
    float padding_x,
    float scale,
    const char* text,
    henka_ui_semantic_color color)
{
    if (context == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }
    return henka_ui_draw_fit_text_centered(
        context,
        bounds,
        padding_x,
        scale,
        text,
        henka_ui_semantic_color_to_vec4(context, color));
}

static bool henka_ui_button_internal(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* label,
    henka_vec4 idle_fill,
    henka_vec4 hover_fill,
    henka_vec4 active_fill,
    henka_vec4 idle_border,
    henka_vec4 accent_color,
    bool emphasized,
    bool keyboard_navigation)
{
    bool active;
    bool clicked;
    bool focused = false;
    bool keyboard_clicked = false;
    bool had_active;
    bool hot;
    bool owns_active;
    bool pressed;
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;
    henka_vec4 border_color;

    /* HENKA UI A2 CONTROL CHROME */
    if (context == NULL || id == NULL || label == NULL ||
        !context->frame_active || !henka_ui_id_is_valid(id))
    {
        return false;
    }
    if (!context->visible)
    {
        return false;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    if (keyboard_navigation)
    {
        if (!henka_ui_register_navigation_id(context, id))
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return false;
        }
        focused = henka_ui_focused_navigation_id_equals(context, id);
        keyboard_clicked = henka_ui_navigation_enter_activates(context, focused);
    }
    hot = henka_ui_control_is_hot(context, bounds);
    pressed = hot && context->mouse_left_pressed;
    had_active = henka_ui_active_id_equals(context, id);
    owns_active = had_active || pressed;
    active = context->mouse_left_down && owns_active;
    clicked = (hot && context->mouse_left_released && owns_active) || keyboard_clicked;

    result = henka_ui_push_rect(
        context,
        bounds,
        active ? active_fill : (hot ? hover_fill : idle_fill));

    border_color =
        emphasized || hot || active || focused
            ? accent_color
            : idle_border;

    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_border(
            context,
            bounds,
            focused ? 2.0f : 1.0f,
            border_color);
    }

    if (result != HENKA_SUCCESS ||
        henka_ui_draw_fit_text_centered(
            context,
            bounds,
            emphasized ?
                HENKA_UI_PRIMARY_BUTTON_TEXT_HORIZONTAL_PADDING :
                HENKA_UI_BUTTON_TEXT_HORIZONTAL_PADDING,
            1.0f,
            label,
            g_ui_text_color) != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return false;
    }

    if (pressed && (!henka_ui_set_active_id(context, id) ||
        (keyboard_navigation && !henka_ui_navigation_focus_from_pointer(context, id))))
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return false;
    }
    if (context->mouse_left_released && owns_active)
    {
        henka_ui_clear_active_id(context);
    }
    if (keyboard_clicked)
    {
        context->consumed_navigation_mask |= HENKA_UI_NAVIGATION_ENTER;
    }
    return clicked;
}

henka_result henka_ui_create(henka_ui_context** out_context)
{
    henka_ui_context* context;

    if (out_context == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_context = NULL;
    context = henka_calloc(1U, sizeof(*context));
    if (context == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    context->theme = HENKA_UI_THEME_LIGHT;
    context->output_scale = 1.0f;
    context->font_app_scale_percent = 100U;
    *out_context = context;
    return HENKA_SUCCESS;
}

void henka_ui_destroy(henka_ui_context* context)
{
    if (context == NULL)
    {
        return;
    }

    henka_free(context->navigation_ids);
    henka_free(context->draw_rects);
    henka_free(context->draw_quads);
    henka_free(context->draw_lines);
    henka_free(context->draw_triangles);
    henka_free(context);
}

henka_result henka_ui_set_theme(
    henka_ui_context* context,
    henka_ui_theme theme)
{
    if (context == NULL ||
        (theme != HENKA_UI_THEME_LIGHT &&
         theme != HENKA_UI_THEME_DARK))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    context->theme = theme;
    return HENKA_SUCCESS;
}

henka_ui_theme henka_ui_get_theme(
    const henka_ui_context* context)
{
    if (context == NULL)
    {
        return HENKA_UI_THEME_LIGHT;
    }

    return context->theme;
}

henka_result henka_ui_begin_frame(
    henka_ui_context* context,
    const henka_ui_frame_desc* frame_desc)
{
    henka_vec2 logical_mouse_position;
    henka_result transform_result;

    if (context == NULL ||
        frame_desc == NULL ||
        context->frame_active ||
        frame_desc->framebuffer_width <= 0 ||
        frame_desc->framebuffer_height <= 0 ||
        !henka_ui_vec2_is_finite(frame_desc->mouse_position) ||
        (frame_desc->text_input == NULL && frame_desc->text_input_size != 0U) ||
        frame_desc->text_input_size > HENKA_UI_TEXT_MAX_BYTES)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    transform_result = henka_ui_context_framebuffer_to_logical(
        context, frame_desc->mouse_position, &logical_mouse_position);
    if (transform_result != HENKA_SUCCESS)
    {
        return transform_result;
    }

    context->frame_active = true;
    context->draw_list_visibility_current = true;
    context->wants_mouse = false;
    context->framebuffer_width = frame_desc->framebuffer_width;
    context->framebuffer_height = frame_desc->framebuffer_height;
    context->mouse_position = logical_mouse_position;
    context->mouse_left_down = frame_desc->mouse_left_down;
    context->mouse_left_pressed = frame_desc->mouse_left_pressed;
    context->mouse_left_released = frame_desc->mouse_left_released;
    context->text_backspace_pressed = frame_desc->text_backspace_pressed;
    context->text_input = frame_desc->text_input;
    context->text_input_size = frame_desc->text_input_size;
    context->hover_tooltip[0] = '\0';
    context->draw_rect_count = 0U;
    context->draw_quad_count = 0U;
    context->draw_line_count = 0U;
    context->draw_triangle_count = 0U;
    context->navigation_id_count = 0U;
    context->navigation_up_pressed =
        frame_desc->navigation_up_pressed;
    context->navigation_down_pressed =
        frame_desc->navigation_down_pressed;
    context->navigation_left_pressed =
        frame_desc->navigation_left_pressed;
    context->navigation_right_pressed =
        frame_desc->navigation_right_pressed;
    context->navigation_enter_pressed =
        frame_desc->navigation_enter_pressed;
    context->navigation_wrap = false;
    context->navigation_enrollment_enabled = true;
    context->consumed_navigation_mask = 0U;
    if (!context->mouse_left_down && !context->mouse_left_released)
    {
        henka_ui_clear_active_id(context);
    }
    return HENKA_SUCCESS;
}

henka_result henka_ui_end_frame(henka_ui_context* context)
{
    if (context == NULL ||
        !context->frame_active ||
        context->flow.active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_ui_finalize_navigation(context);
    henka_ui_flush_hover_tooltip(context);

    context->frame_active = false;
    context->mouse_left_pressed = false;
    context->mouse_left_released = false;
    return HENKA_SUCCESS;
}

void henka_ui_set_visible(henka_ui_context* context, bool visible)
{
    if (context != NULL)
    {
        /* A retained visible panel must not outlive Hide, and a hidden-only
         * overlay must not flash when the panels reopen. Only a fresh frame
         * validates the presentation again, even after Hide then Show. The
         * command storage and font resources remain owned and reusable. */
        if (context->visible != visible)
            context->draw_list_visibility_current = false;
        context->visible = visible;
        if (!visible)
        {
            henka_ui_clear_active_id(context);
            henka_ui_clear_focused_text_id(context);
            henka_ui_clear_focused_navigation_id(context);
            context->consumed_navigation_mask = 0U;
            context->wants_mouse = false;
        }
    }
}

void henka_ui_reset_navigation_focus(henka_ui_context* context)
{
    henka_ui_clear_focused_navigation_id(context);
}

void henka_ui_set_navigation_wrap(henka_ui_context* context, bool wrap)
{
    if (context != NULL && context->frame_active)
    {
        context->navigation_wrap = wrap;
    }
}

void henka_ui_set_navigation_enrollment(henka_ui_context* context, bool enabled)
{
    if (context != NULL && context->frame_active)
    {
        context->navigation_enrollment_enabled = enabled;
    }
}

bool henka_ui_is_visible(const henka_ui_context* context)
{
    return context != NULL && context->visible;
}

bool henka_ui_get_wants_mouse(const henka_ui_context* context)
{
    return context != NULL && context->wants_mouse;
}

henka_vec2 henka_ui_get_mouse_position(const henka_ui_context* context)
{
    if (context == NULL)
    {
        return (henka_vec2){0.0f, 0.0f};
    }
    return context->mouse_position;
}

const char* henka_ui_get_text_input(
    const henka_ui_context* context,
    size_t* out_text_size)
{
    if (out_text_size != NULL)
    {
        *out_text_size = context == NULL ? 0U : context->text_input_size;
    }
    return context == NULL ? NULL : context->text_input;
}

henka_result henka_ui_text_field(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    char* value,
    size_t value_capacity,
    bool* out_changed)
{
    char candidate[HENKA_UI_TEXT_MAX_BYTES + 1U];
    henka_ui_draw_checkpoint checkpoint;
    size_t candidate_length;
    size_t value_length;
    size_t input_index;
    bool focused;
    bool hot;
    bool requested_focus;
    bool changed = false;
    henka_result result;

    if (out_changed != NULL)
    {
        *out_changed = false;
    }
    if (context == NULL || id == NULL || value == NULL || out_changed == NULL ||
        !context->frame_active || !context->visible || !henka_ui_id_is_valid(id) ||
        !henka_ui_rect_is_finite(bounds) || bounds.width <= 0.0f || bounds.height <= 0.0f ||
        value_capacity == 0U || value_capacity > sizeof(candidate) ||
        !henka_checked_c_string_length(value, value_capacity - 1U, &value_length))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    hot = henka_ui_control_is_hot(context, bounds);
    focused = henka_ui_focused_text_id_equals(context, id);
    requested_focus = focused;
    if (hot)
    {
        context->wants_mouse = true;
    }
    if (context->mouse_left_pressed)
    {
        requested_focus = hot;
    }

    memcpy(candidate, value, value_length + 1U);
    candidate_length = value_length;
    if (requested_focus && context->text_backspace_pressed && candidate_length > 0U)
    {
        do
        {
            --candidate_length;
        } while (candidate_length > 0U &&
                 (((unsigned char)candidate[candidate_length] & 0xC0U) == 0x80U));
        candidate[candidate_length] = '\0';
        changed = true;
    }
    if (requested_focus && context->text_input_size > 0U)
    {
        if (context->text_input == NULL ||
            context->text_input_size > value_capacity - 1U - candidate_length)
        {
            return HENKA_ERROR_LIMIT;
        }
        for (input_index = 0U; input_index < context->text_input_size; ++input_index)
        {
            const unsigned char character = (unsigned char)context->text_input[input_index];
            if (character < 0x20U || character == 0x7FU)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
        memcpy(candidate + candidate_length, context->text_input, context->text_input_size);
        candidate_length += context->text_input_size;
        candidate[candidate_length] = '\0';
        changed = true;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    result = henka_ui_push_rect(
        context,
        bounds,
        requested_focus ? g_ui_selected_fill : (hot ? g_ui_button_hover : g_ui_value_fill));
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_border(
            context,
            bounds,
            1.0f,
            requested_focus ? g_ui_heading_color : g_ui_panel_border);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text(
            context,
            bounds,
            8.0f,
            bounds.y + (bounds.height - 8.0f) * 0.5f,
            1.0f,
            candidate,
            g_ui_text_color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return result;
    }

    if (requested_focus)
    {
        if (!henka_ui_set_focused_text_id(context, id))
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    else if (focused)
    {
        henka_ui_clear_focused_text_id(context);
    }
    if (changed)
    {
        memcpy(value, candidate, candidate_length + 1U);
        *out_changed = true;
    }
    return HENKA_SUCCESS;
}

henka_result henka_ui_custom_interaction(
    henka_ui_context* context,
    const char* id,
    bool pointer_inside,
    bool enabled,
    henka_ui_interaction_state* out_state)
{
    bool had_active;
    bool competing_active;
    bool pressed;
    bool owns_active;

    if (out_state != NULL)
    {
        *out_state = (henka_ui_interaction_state){0};
    }
    if (context == NULL || id == NULL || out_state == NULL ||
        !context->frame_active || !henka_ui_id_is_valid(id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!enabled || !context->visible)
    {
        return HENKA_SUCCESS;
    }

    had_active = henka_ui_active_id_equals(context, id);
    competing_active = context->active_id_set && !had_active;
    pressed = pointer_inside && context->mouse_left_pressed && !competing_active;
    owns_active = had_active || pressed;

    out_state->hovered = pointer_inside && !competing_active;
    out_state->pressed = pressed;
    out_state->held = context->mouse_left_down && owns_active;
    out_state->active = owns_active && (context->mouse_left_down || context->mouse_left_released);
    out_state->released = context->mouse_left_released && owns_active;

    if (out_state->hovered || out_state->active)
    {
        context->wants_mouse = true;
    }
    if (pressed && !henka_ui_set_active_id(context, id))
    {
        *out_state = (henka_ui_interaction_state){0};
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (out_state->released)
    {
        henka_ui_clear_active_id(context);
    }
    return HENKA_SUCCESS;
}
unsigned int henka_ui_get_consumed_navigation_mask(
    const henka_ui_context* context)
{
    if (context == NULL)
    {
        return 0U;
    }

    return context->consumed_navigation_mask;
}

size_t henka_ui_get_draw_rect_count(const henka_ui_context* context)
{
    if (context == NULL)
    {
        return 0U;
    }

    return context->draw_rect_count;
}

size_t henka_ui_get_draw_line_count(const henka_ui_context* context)
{
    if (context == NULL)
    {
        return 0U;
    }

    return context->draw_line_count;
}

size_t henka_ui_get_draw_triangle_count(const henka_ui_context* context)
{
    if (context == NULL)
    {
        return 0U;
    }

    return context->draw_triangle_count;
}

henka_result henka_ui_overlay_rect(henka_ui_context* context, henka_ui_rect bounds, henka_vec4 color)
{
    if (context == NULL || !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_ui_push_rect(context, bounds, color);
}

henka_result henka_ui_overlay_linear_gradient(
    henka_ui_context* context,
    henka_ui_rect bounds,
    henka_vec4 start,
    henka_vec4 end,
    bool vertical)
{
    henka_ui_draw_quad* quad;
    henka_result result;
    const double right = (double)bounds.x + (double)bounds.width;
    const double bottom = (double)bounds.y + (double)bounds.height;

    if (context == NULL || !context->frame_active ||
        !henka_ui_rect_is_finite(bounds) || bounds.width <= 0.0f || bounds.height <= 0.0f ||
        !isfinite(right) || !isfinite(bottom) ||
        right > (double)FLT_MAX || bottom > (double)FLT_MAX ||
        !henka_ui_vec4_is_finite(start) || !henka_ui_vec4_is_finite(end))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_ui_context_reserve_draw_quads(context, 1U);
    if (result != HENKA_SUCCESS) return result;
    quad = &context->draw_quads[context->draw_quad_count];
    quad->kind = vertical ? HENKA_UI_DRAW_QUAD_GRADIENT_VERTICAL :
        HENKA_UI_DRAW_QUAD_GRADIENT_HORIZONTAL;
    quad->bounds = bounds;
    quad->color = start;
    quad->payload.gradient_end = end;
    ++context->draw_quad_count;
    return HENKA_SUCCESS;
}

static bool henka_ui_picker_bounds_valid(henka_ui_rect bounds)
{
    const double right = (double)bounds.x + (double)bounds.width;
    const double bottom = (double)bounds.y + (double)bounds.height;
    return henka_ui_rect_is_finite(bounds) && bounds.width >= 6.0f &&
        bounds.height >= 6.0f && right <= (double)FLT_MAX &&
        bottom <= (double)FLT_MAX && (float)right > bounds.x &&
        (float)bottom > bounds.y;
}

static float henka_ui_picker_fraction(float pointer, float origin, float extent)
{
    const double fraction = ((double)pointer - (double)origin) / (double)extent;
    return (float)fmax(0.0, fmin(1.0, fraction));
}

static henka_vec4 henka_ui_picker_hue(float hue)
{
    const float sector = hue * 6.0f;
    const float x = 1.0f - fabsf(fmodf(sector, 2.0f) - 1.0f);
    if (sector < 1.0f) return (henka_vec4){1.0f, x, 0.0f, 1.0f};
    if (sector < 2.0f) return (henka_vec4){x, 1.0f, 0.0f, 1.0f};
    if (sector < 3.0f) return (henka_vec4){0.0f, 1.0f, x, 1.0f};
    if (sector < 4.0f) return (henka_vec4){0.0f, x, 1.0f, 1.0f};
    if (sector < 5.0f) return (henka_vec4){x, 0.0f, 1.0f, 1.0f};
    return (henka_vec4){1.0f, 0.0f, x, 1.0f};
}

static bool henka_ui_unit_color(henka_vec3 color)
{
    return isfinite(color.x) && isfinite(color.y) && isfinite(color.z) &&
        color.x >= 0.0f && color.x <= 1.0f && color.y >= 0.0f && color.y <= 1.0f &&
        color.z >= 0.0f && color.z <= 1.0f;
}

static float henka_ui_srgb_to_linear(float encoded)
{
    const double value = (double)encoded;
    return (float)(value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4));
}

static float henka_ui_linear_to_srgb(float linear)
{
    const double value = (double)linear;
    return (float)(value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1.0 / 2.4) - 0.055);
}

henka_result henka_ui_hsv_to_linear_rgb(henka_vec3 hsv, henka_vec3* out_rgb)
{
    if (!out_rgb || !henka_ui_unit_color(hsv)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_vec4 hue = henka_ui_picker_hue(hsv.x);
    const float base = (1.0f - hsv.y) * hsv.z;
    const float chroma = hsv.y * hsv.z;
    const henka_vec3 candidate = {
        henka_ui_srgb_to_linear(fminf(1.0f, base + chroma * hue.x)),
        henka_ui_srgb_to_linear(fminf(1.0f, base + chroma * hue.y)),
        henka_ui_srgb_to_linear(fminf(1.0f, base + chroma * hue.z))};
    *out_rgb = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_ui_linear_rgb_to_hsv(henka_vec3 rgb, henka_vec3* out_hsv)
{
    if (!out_hsv || !henka_ui_unit_color(rgb)) return HENKA_ERROR_INVALID_ARGUMENT;
    const float red = henka_ui_linear_to_srgb(rgb.x);
    const float green = henka_ui_linear_to_srgb(rgb.y);
    const float blue = henka_ui_linear_to_srgb(rgb.z);
    const float maximum = fmaxf(red, fmaxf(green, blue));
    const float minimum = fminf(red, fminf(green, blue));
    const float chroma = maximum - minimum;
    henka_vec3 candidate = {0.0f, 0.0f, maximum};
    if (chroma > 0.0f)
    {
        if (maximum == red) candidate.x = (green - blue) / chroma;
        else if (maximum == green) candidate.x = 2.0f + (blue - red) / chroma;
        else candidate.x = 4.0f + (red - green) / chroma;
        candidate.x /= 6.0f;
        if (candidate.x < 0.0f) candidate.x += 1.0f;
        candidate.y = chroma / maximum;
    }
    *out_hsv = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_ui_hsv_picker(
    henka_ui_context* context, const char* sv_id, const char* hue_id,
    henka_ui_rect sv_bounds, henka_ui_rect hue_bounds,
    henka_vec3* hsv, bool* out_changed)
{
    henka_ui_draw_checkpoint checkpoint;
    henka_ui_interaction_state sv_interaction = {0};
    henka_ui_interaction_state hue_interaction = {0};
    henka_vec3 candidate;
    henka_vec2 pointer;
    henka_result result;
    const henka_vec4 white = {1.0f, 1.0f, 1.0f, 1.0f};
    const henka_vec4 black = {0.0f, 0.0f, 0.0f, 1.0f};
    const henka_vec4 transparent_black = {0.0f, 0.0f, 0.0f, 0.0f};
    if (out_changed != NULL) *out_changed = false;
    if (context == NULL || !context->frame_active || hsv == NULL ||
        out_changed == NULL || !henka_ui_id_is_valid(sv_id) ||
        !henka_ui_id_is_valid(hue_id) || strcmp(sv_id, hue_id) == 0 ||
        !henka_ui_picker_bounds_valid(sv_bounds) || !henka_ui_picker_bounds_valid(hue_bounds) ||
        !henka_ui_unit_color(*hsv) ||
        !((double)sv_bounds.x + sv_bounds.width < hue_bounds.x ||
          (double)hue_bounds.x + hue_bounds.width < sv_bounds.x ||
          (double)sv_bounds.y + sv_bounds.height < hue_bounds.y ||
          (double)hue_bounds.y + hue_bounds.height < sv_bounds.y))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (!context->visible) return HENKA_SUCCESS;
    pointer = henka_ui_get_mouse_position(context);
    if (!henka_ui_vec2_is_finite(pointer)) return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = *hsv;
    henka_ui_capture_checkpoint(context, &checkpoint);
    result = henka_ui_custom_interaction(context, sv_id,
        henka_ui_rect_contains(sv_bounds, pointer), true, &sv_interaction);
    if (result == HENKA_SUCCESS)
        result = henka_ui_custom_interaction(context, hue_id,
            henka_ui_rect_contains(hue_bounds, pointer), true, &hue_interaction);
    if (sv_interaction.active || sv_interaction.pressed)
    {
        candidate.y = henka_ui_picker_fraction(pointer.x, sv_bounds.x, sv_bounds.width);
        candidate.z = 1.0f - henka_ui_picker_fraction(pointer.y, sv_bounds.y, sv_bounds.height);
    }
    if (hue_interaction.active || hue_interaction.pressed)
        candidate.x = henka_ui_picker_fraction(pointer.y, hue_bounds.y, hue_bounds.height);
    if (result == HENKA_SUCCESS)
        result = henka_ui_overlay_linear_gradient(context, sv_bounds, white,
            henka_ui_picker_hue(candidate.x), false);
    if (result == HENKA_SUCCESS)
        result = henka_ui_overlay_linear_gradient(context, sv_bounds, transparent_black, black, true);
    for (unsigned int segment = 0U; segment < 6U && result == HENKA_SUCCESS; ++segment)
    {
        const float first = (float)segment / 6.0f;
        const float last = (float)(segment + 1U) / 6.0f;
        const float y0 = (float)((double)hue_bounds.y + (double)hue_bounds.height * first);
        const float y1 = (float)((double)hue_bounds.y + (double)hue_bounds.height * last);
        result = henka_ui_overlay_linear_gradient(context,
            (henka_ui_rect){hue_bounds.x, y0, hue_bounds.width, y1-y0},
            henka_ui_picker_hue(first), henka_ui_picker_hue(last), true);
    }
    if (result == HENKA_SUCCESS)
    {
        const float diameter = fminf(10.0f, fminf(sv_bounds.width, sv_bounds.height));
        const henka_ui_rect marker = {
            sv_bounds.x + candidate.y * (sv_bounds.width - diameter),
            sv_bounds.y + (1.0f - candidate.z) * (sv_bounds.height - diameter),
            diameter, diameter};
        result = henka_ui_push_border(context, marker, 2.0f, black);
        if (result == HENKA_SUCCESS)
            result = henka_ui_push_border(context,
                (henka_ui_rect){marker.x+1.0f, marker.y+1.0f, diameter-2.0f, diameter-2.0f},
                1.0f, white);
    }
    if (result == HENKA_SUCCESS)
    {
        const henka_ui_rect marker = {hue_bounds.x,
            hue_bounds.y + candidate.x * (hue_bounds.height - 4.0f), hue_bounds.width, 4.0f};
        result = henka_ui_overlay_rect(context, marker, black);
        if (result == HENKA_SUCCESS)
            result = henka_ui_overlay_rect(context,
                (henka_ui_rect){marker.x, marker.y+1.0f, marker.width, 2.0f}, white);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return result;
    }
    *out_changed = candidate.x != hsv->x || candidate.y != hsv->y || candidate.z != hsv->z;
    *hsv = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_ui_overlay_line(henka_ui_context* context, henka_vec2 start, henka_vec2 end, float thickness, henka_vec4 color)
{
    if (context == NULL || !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_ui_push_line(context, start, end, thickness, color);
}

henka_result henka_ui_overlay_triangle(
    henka_ui_context* context,
    henka_vec2 first,
    henka_vec2 second,
    henka_vec2 third,
    henka_vec4 color)
{
    if (context == NULL || !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_ui_push_triangle(context, first, second, third, color);
}

henka_result henka_ui_overlay_disc(
    henka_ui_context* context,
    henka_vec2 center,
    float radius,
    henka_vec4 color)
{
    henka_ui_draw_checkpoint checkpoint;
    const float step = radius * 2.0f / (float)HENKA_UI_OVERLAY_DISC_SAMPLES;
    size_t index;

    if (context == NULL || !context->frame_active ||
        !henka_ui_vec2_is_finite(center) || !henka_ui_float_is_finite(radius) ||
        radius <= 0.0f || !henka_ui_vec4_is_finite(color))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    for (index = 0U; index < HENKA_UI_OVERLAY_DISC_SAMPLES; ++index)
    {
        const float normalized =
            (((float)index + 0.5f) / (float)HENKA_UI_OVERLAY_DISC_SAMPLES) * 2.0f - 1.0f;
        const float half_width = radius * sqrtf(fmaxf(0.0f, 1.0f - normalized * normalized));
        const float y = center.y - radius + ((float)index + 0.5f) * step;
        const henka_result result = henka_ui_push_line(
            context,
            (henka_vec2){center.x - half_width, y},
            (henka_vec2){center.x + half_width, y},
            step + 0.75f,
            color);

        if (result != HENKA_SUCCESS)
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return result;
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_ui_overlay_circle(
    henka_ui_context* context,
    henka_vec2 center,
    float radius,
    float thickness,
    henka_vec4 color)
{
    henka_vec2 points[HENKA_UI_OVERLAY_DISC_SAMPLES + 1U];
    size_t index;

    if (context == NULL || !context->frame_active ||
        !henka_ui_vec2_is_finite(center) || !henka_ui_float_is_finite(radius) ||
        radius <= 0.0f || !henka_ui_float_is_finite(thickness) || thickness <= 0.0f ||
        !henka_ui_vec4_is_finite(color))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index <= HENKA_UI_OVERLAY_DISC_SAMPLES; ++index)
    {
        const float angle = HENKA_PI * 2.0f * (float)index /
            (float)HENKA_UI_OVERLAY_DISC_SAMPLES;
        points[index] = (henka_vec2){
            center.x + cosf(angle) * radius,
            center.y + sinf(angle) * radius};
    }
    return henka_ui_overlay_polyline(
        context,
        points,
        HENKA_UI_OVERLAY_DISC_SAMPLES + 1U,
        thickness,
        color);
}

henka_result henka_ui_overlay_polyline(
    henka_ui_context* context,
    const henka_vec2* points,
    size_t point_count,
    float thickness,
    henka_vec4 color)
{
    henka_ui_draw_checkpoint checkpoint;
    size_t index;

    if (context == NULL || !context->frame_active || points == NULL ||
        point_count < 2U || !henka_ui_float_is_finite(thickness) ||
        thickness <= 0.0f || !henka_ui_vec4_is_finite(color))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < point_count; ++index)
    {
        if (!henka_ui_vec2_is_finite(points[index]))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    for (index = 0U; index + 1U < point_count; ++index)
    {
        const henka_result result =
            henka_ui_push_line(context, points[index], points[index + 1U], thickness, color);
        if (result != HENKA_SUCCESS)
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return result;
        }
    }

    return HENKA_SUCCESS;
}
bool henka_ui_rect_contains(henka_ui_rect rect, henka_vec2 point)
{
    if (!henka_ui_rect_is_finite(rect) || !henka_ui_vec2_is_finite(point) ||
        rect.width <= 0.0f || rect.height <= 0.0f)
    {
        return false;
    }

    return point.x >= rect.x &&
        point.y >= rect.y &&
        point.x < rect.x + rect.width &&
        point.y < rect.y + rect.height;
}

static float henka_ui_scroll_clamp_offset(
    float offset,
    float content_height,
    float viewport_height)
{
    const float maximum_offset = content_height - viewport_height;

    if (!henka_ui_float_is_finite(offset) || offset < 0.0f ||
        !henka_ui_float_is_finite(content_height) || content_height < 0.0f ||
        !henka_ui_float_is_finite(viewport_height) || viewport_height <= 0.0f ||
        content_height <= viewport_height)
    {
        return 0.0f;
    }
    return offset > maximum_offset ? maximum_offset : offset;
}

henka_result henka_ui_scroll_state_set_content(
    henka_ui_scroll_state* state,
    float content_height,
    float viewport_height)
{
    if (state == NULL || !henka_ui_float_is_finite(content_height) ||
        content_height < 0.0f || !henka_ui_float_is_finite(viewport_height) ||
        viewport_height <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    state->content_height = content_height;
    state->viewport_height = viewport_height;
    state->offset = henka_ui_scroll_clamp_offset(
        state->offset,
        content_height,
        viewport_height);
    return HENKA_SUCCESS;
}

henka_result henka_ui_scroll_state_apply_delta(
    henka_ui_scroll_state* state,
    float delta_pixels)
{
    double requested_offset;

    if (state == NULL || !henka_ui_float_is_finite(delta_pixels) ||
        !henka_ui_float_is_finite(state->content_height) ||
        !henka_ui_float_is_finite(state->viewport_height) ||
        state->content_height < 0.0f || state->viewport_height <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    state->offset = henka_ui_scroll_clamp_offset(
        state->offset,
        state->content_height,
        state->viewport_height);
    if (state->content_height <= state->viewport_height || delta_pixels == 0.0f)
    {
        return HENKA_SUCCESS;
    }
    requested_offset = (double)state->offset + (double)delta_pixels;
    if (!isfinite(requested_offset))
    {
        requested_offset = delta_pixels < 0.0f ? 0.0 : (double)FLT_MAX;
    }
    if (requested_offset < 0.0)
    {
        requested_offset = 0.0;
    }
    if (requested_offset > (double)FLT_MAX)
    {
        requested_offset = (double)FLT_MAX;
    }
    state->offset = henka_ui_scroll_clamp_offset(
        (float)requested_offset,
        state->content_height,
        state->viewport_height);
    return HENKA_SUCCESS;
}

henka_result henka_ui_scrollbar_thumb_height(
    float content_height,
    float viewport_height,
    float track_height,
    float* out_thumb_height)
{
    float thumb_height;

    if (out_thumb_height != NULL) *out_thumb_height = 0.0f;
    if (out_thumb_height == NULL || !henka_ui_float_is_finite(content_height) ||
        !henka_ui_float_is_finite(viewport_height) ||
        !henka_ui_float_is_finite(track_height) || content_height <= viewport_height ||
        viewport_height <= 0.0f || track_height <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    thumb_height = track_height * viewport_height / content_height;
    if (!henka_ui_float_is_finite(thumb_height))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (thumb_height < 24.0f) thumb_height = 24.0f;
    if (thumb_height > track_height) thumb_height = track_height;
    *out_thumb_height = thumb_height;
    return HENKA_SUCCESS;
}

henka_result henka_ui_scrollbar_thumb_offset(
    float scroll_offset,
    float content_height,
    float viewport_height,
    float track_height,
    float thumb_height,
    float* out_thumb_offset)
{
    const float maximum_offset = content_height - viewport_height;
    const float travel = track_height - thumb_height;

    if (out_thumb_offset != NULL) *out_thumb_offset = 0.0f;
    if (out_thumb_offset == NULL || !henka_ui_float_is_finite(scroll_offset) ||
        !henka_ui_float_is_finite(content_height) ||
        !henka_ui_float_is_finite(viewport_height) ||
        !henka_ui_float_is_finite(track_height) ||
        !henka_ui_float_is_finite(thumb_height) || content_height <= viewport_height ||
        viewport_height <= 0.0f || track_height <= 0.0f || thumb_height <= 0.0f ||
        thumb_height > track_height || maximum_offset <= 0.0f || travel <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_thumb_offset = travel * henka_ui_scroll_clamp_offset(
        scroll_offset,
        content_height,
        viewport_height) / maximum_offset;
    return HENKA_SUCCESS;
}

henka_result henka_ui_scroll_state_set_from_scrollbar(
    henka_ui_scroll_state* state,
    float pointer_y,
    float track_y,
    float track_height,
    float thumb_height,
    float grab_offset)
{
    float travel;
    float thumb_y;
    float normalized;

    if (state == NULL || !henka_ui_float_is_finite(pointer_y) ||
        !henka_ui_float_is_finite(track_y) || !henka_ui_float_is_finite(track_height) ||
        !henka_ui_float_is_finite(thumb_height) || !henka_ui_float_is_finite(grab_offset) ||
        track_height <= 0.0f || thumb_height <= 0.0f || thumb_height > track_height ||
        state->content_height <= state->viewport_height)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    travel = track_height - thumb_height;
    if (travel <= 0.0f)
    {
        state->offset = 0.0f;
        return HENKA_SUCCESS;
    }
    thumb_y = pointer_y - grab_offset - track_y;
    if (thumb_y < 0.0f) thumb_y = 0.0f;
    if (thumb_y > travel) thumb_y = travel;
    normalized = thumb_y / travel;
    state->offset = henka_ui_scroll_clamp_offset(
        normalized * (state->content_height - state->viewport_height),
        state->content_height,
        state->viewport_height);
    return HENKA_SUCCESS;
}

henka_result henka_ui_flow_begin(
    henka_ui_context* context,
    const henka_ui_flow_desc* desc)
{
    double cursor_y;

    if (context == NULL ||
        desc == NULL ||
        !context->frame_active ||
        context->flow.active ||
        !henka_ui_rect_is_finite(desc->bounds) ||
        !henka_ui_float_is_finite(desc->scroll_offset) ||
        !henka_ui_float_is_finite(desc->row_spacing) ||
        !henka_ui_float_is_finite(desc->indent_width) ||
        desc->bounds.width <= 0.0f ||
        desc->bounds.height <= 0.0f ||
        desc->scroll_offset < 0.0f ||
        desc->row_spacing < 0.0f ||
        desc->indent_width < 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    cursor_y = (double)desc->bounds.y -
        (double)desc->scroll_offset;
    if (!isfinite(cursor_y) ||
        cursor_y < -(double)FLT_MAX ||
        cursor_y > (double)FLT_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    context->flow.active = true;
    context->flow.bounds = desc->bounds;
    context->flow.scroll_offset = desc->scroll_offset;
    context->flow.row_spacing = desc->row_spacing;
    context->flow.indent_width = desc->indent_width;
    context->flow.cursor_y = (float)cursor_y;
    context->flow.content_height = 0.0f;
    return HENKA_SUCCESS;
}

henka_result henka_ui_flow_next_row(
    henka_ui_context* context,
    float row_height,
    size_t indent_level,
    henka_ui_rect* out_bounds,
    bool* out_visible)
{
    double content_offset;
    double indent;
    double row_x;
    double row_y;
    double row_width;
    double row_bottom;
    double clip_bottom;
    double next_content_height;

    if (out_bounds != NULL)
    {
        *out_bounds = (henka_ui_rect){0.0f, 0.0f, 0.0f, 0.0f};
    }
    if (out_visible != NULL)
    {
        *out_visible = false;
    }

    if (context == NULL ||
        !context->frame_active ||
        !context->flow.active ||
        out_bounds == NULL ||
        out_visible == NULL ||
        !henka_ui_float_is_finite(row_height) ||
        row_height <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    indent = (double)context->flow.indent_width *
        (double)indent_level;
    content_offset = (double)context->flow.content_height;
    if (context->flow.content_height > 0.0f)
    {
        content_offset += (double)context->flow.row_spacing;
    }

    row_x = (double)context->flow.bounds.x + indent;
    row_y = (double)context->flow.bounds.y -
        (double)context->flow.scroll_offset +
        content_offset;
    row_width = (double)context->flow.bounds.width - indent;
    row_bottom = row_y + (double)row_height;
    clip_bottom = (double)context->flow.bounds.y +
        (double)context->flow.bounds.height;
    next_content_height =
        content_offset + (double)row_height;

    if (!isfinite(indent) ||
        !isfinite(content_offset) ||
        !isfinite(row_x) ||
        !isfinite(row_y) ||
        !isfinite(row_width) ||
        !isfinite(row_bottom) ||
        !isfinite(clip_bottom) ||
        !isfinite(next_content_height) ||
        row_width <= 0.0 ||
        row_x < -(double)FLT_MAX ||
        row_x > (double)FLT_MAX ||
        row_y < -(double)FLT_MAX ||
        row_y > (double)FLT_MAX ||
        row_bottom < -(double)FLT_MAX ||
        row_bottom > (double)FLT_MAX ||
        row_width > (double)FLT_MAX ||
        next_content_height < 0.0 ||
        next_content_height > (double)FLT_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_bounds = (henka_ui_rect){
        (float)row_x,
        (float)row_y,
        (float)row_width,
        row_height};

    *out_visible =
        row_bottom > (double)context->flow.bounds.y &&
        row_y < clip_bottom;

    context->flow.content_height =
        (float)next_content_height;
    context->flow.cursor_y =
        (float)row_bottom;
    return HENKA_SUCCESS;
}

henka_result henka_ui_flow_end(
    henka_ui_context* context,
    float* out_content_height)
{
    float content_height;

    if (out_content_height != NULL)
    {
        *out_content_height = 0.0f;
    }

    if (context == NULL ||
        !context->frame_active ||
        !context->flow.active ||
        out_content_height == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    content_height = context->flow.content_height;
    context->flow.active = false;
    context->flow.bounds =
        (henka_ui_rect){0.0f, 0.0f, 0.0f, 0.0f};
    context->flow.scroll_offset = 0.0f;
    context->flow.row_spacing = 0.0f;
    context->flow.indent_width = 0.0f;
    context->flow.cursor_y = 0.0f;
    context->flow.content_height = 0.0f;
    *out_content_height = content_height;
    return HENKA_SUCCESS;
}

henka_result henka_ui_disclosure_row(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* label,
    bool* expanded,
    bool* out_changed)
{
    bool active;
    bool clicked;
    bool focused;
    bool had_active;
    bool hot;
    bool owns_active;
    bool pressed;
    bool requested_expanded;
    bool original_expanded;
    unsigned int keyboard_consumed_mask;
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;
    henka_vec4 fill;
    float center_y;
    float arrow_x;

    if (out_changed != NULL)
    {
        *out_changed = false;
    }

    if (context == NULL ||
        id == NULL ||
        label == NULL ||
        expanded == NULL ||
        out_changed == NULL ||
        !context->frame_active ||
        !henka_ui_id_is_valid(id) ||
        !henka_ui_rect_is_finite(bounds) ||
        bounds.width <= 0.0f ||
        bounds.height <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    if (!henka_ui_register_navigation_id(context, id))
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    original_expanded = *expanded;
    requested_expanded = original_expanded;
    keyboard_consumed_mask = 0U;
    focused =
        henka_ui_focused_navigation_id_equals(context, id);

    if (focused && context->navigation_enter_pressed)
    {
        requested_expanded = !requested_expanded;
        keyboard_consumed_mask |= HENKA_UI_NAVIGATION_ENTER;
    }
    if (focused && context->navigation_left_pressed)
    {
        requested_expanded = false;
        keyboard_consumed_mask |= HENKA_UI_NAVIGATION_LEFT;
    }
    if (focused && context->navigation_right_pressed)
    {
        requested_expanded = true;
        keyboard_consumed_mask |= HENKA_UI_NAVIGATION_RIGHT;
    }

    hot = henka_ui_control_is_hot(context, bounds);
    pressed = hot && context->mouse_left_pressed;
    had_active = henka_ui_active_id_equals(context, id);
    owns_active = had_active || pressed;
    active = context->mouse_left_down && owns_active;
    clicked = hot && context->mouse_left_released && owns_active;

    if (clicked)
    {
        requested_expanded = !requested_expanded;
    }

    fill = active
        ? g_ui_button_active
        : (hot ? g_ui_button_hover : g_ui_row_fill);

    result = henka_ui_push_rect(context, bounds, fill);
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x,
                bounds.y + bounds.height - 1.0f,
                bounds.width,
                1.0f},
            g_ui_panel_separator);
    }

    if (result == HENKA_SUCCESS && focused)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x,
                bounds.y + 2.0f,
                2.0f,
                bounds.height - 4.0f},
            g_ui_heading_color);
    }

    center_y = bounds.y + bounds.height * 0.5f;
    arrow_x = bounds.x + 10.0f;
    if (result == HENKA_SUCCESS)
    {
        if (requested_expanded)
        {
            result = henka_ui_push_line(
                context,
                (henka_vec2){arrow_x - 3.0f, center_y - 2.0f},
                (henka_vec2){arrow_x, center_y + 2.0f},
                1.0f,
                g_ui_heading_color);
            if (result == HENKA_SUCCESS)
            {
                result = henka_ui_push_line(
                    context,
                    (henka_vec2){arrow_x, center_y + 2.0f},
                    (henka_vec2){arrow_x + 3.0f, center_y - 2.0f},
                    1.0f,
                    g_ui_heading_color);
            }
        }
        else
        {
            result = henka_ui_push_line(
                context,
                (henka_vec2){arrow_x - 2.0f, center_y - 3.0f},
                (henka_vec2){arrow_x + 2.0f, center_y},
                1.0f,
                g_ui_heading_color);
            if (result == HENKA_SUCCESS)
            {
                result = henka_ui_push_line(
                    context,
                    (henka_vec2){arrow_x + 2.0f, center_y},
                    (henka_vec2){arrow_x - 2.0f, center_y + 3.0f},
                    1.0f,
                    g_ui_heading_color);
            }
        }
    }

    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text_centered(
            context,
            bounds,
            24.0f,
            1.0f,
            label,
            g_ui_text_color);
    }

    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return result;
    }

    if (pressed)
    {
        if (!henka_ui_set_active_id(context, id) ||
            !henka_ui_navigation_focus_from_pointer(context, id))
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    if (context->mouse_left_released && owns_active)
    {
        henka_ui_clear_active_id(context);
    }

    *expanded = requested_expanded;
    *out_changed =
        requested_expanded != original_expanded;
    context->consumed_navigation_mask |=
        keyboard_consumed_mask;
    return HENKA_SUCCESS;
}
static henka_result henka_ui_measure_text_raw(
    const char* text,
    float scale,
    int* out_width,
    int* out_height)
{
    int current_width;
    int line_width;
    int lines;
    size_t index;
    size_t text_length;

    if (out_width != NULL)
    {
        *out_width = 0;
    }
    if (out_height != NULL)
    {
        *out_height = 0;
    }

    if (text == NULL || out_width == NULL || out_height == NULL ||
        !henka_ui_float_is_finite(scale) || scale <= 0.0f || scale > HENKA_UI_MAX_SCALE ||
        !henka_checked_c_string_length(text, HENKA_UI_TEXT_MAX_BYTES, &text_length))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    line_width = 0;
    current_width = 0;
    lines = 1;

    for (index = 0U; index < text_length; ++index)
    {
        if (text[index] == '\n')
        {
            if (line_width > current_width)
            {
                current_width = line_width;
            }
            line_width = 0;
            lines += 1;
            continue;
        }

        line_width += (int)(6.0f * scale);
    }

    if (line_width > current_width)
    {
        current_width = line_width;
    }

    *out_width = current_width > 0 ? current_width - (int)scale : 0;
    *out_height = (int)(lines * 7.0f * scale + (lines - 1) * scale);
    return HENKA_SUCCESS;
}

henka_result henka_ui_measure_text(
    const char* text,
    float scale,
    int* out_width,
    int* out_height)
{
    return henka_ui_measure_text_raw(text, scale, out_width, out_height);
}

henka_result henka_ui_measure_text_for_context(
    const henka_ui_context* context,
    const char* text,
    float scale,
    int* out_width,
    int* out_height)
{
    if (context == NULL)
    {
        if (out_width != NULL)
        {
            *out_width = 0;
        }
        if (out_height != NULL)
        {
            *out_height = 0;
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (context->font_profile != NULL)
    {
        return henka_ui_measure_font_text(context, text, scale, out_width, out_height);
    }

    return henka_ui_measure_text_raw(
        text,
        scale,
        out_width,
        out_height);
}

henka_result henka_ui_measure_text_byte_offsets_x_for_context(
    const henka_ui_context* context,
    const char* text,
    size_t text_byte_count,
    const size_t* byte_offsets,
    size_t byte_offset_count,
    float scale,
    float* out_x_positions)
{
    double cursor_x = 0.0;
    size_t offset_index = 0U;
    size_t byte_index;
    size_t index;

    if ((byte_offset_count > 0U &&
         (byte_offsets == NULL || out_x_positions == NULL)) ||
        byte_offset_count > HENKA_UI_TEXT_MAX_BYTES + 1U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < byte_offset_count; ++index)
    {
        out_x_positions[index] = 0.0f;
    }
    if (context == NULL || text == NULL ||
        text_byte_count > HENKA_UI_TEXT_MAX_BYTES ||
        memchr(text, '\0', text_byte_count) != NULL ||
        memchr(text, '\n', text_byte_count) != NULL ||
        memchr(text, '\r', text_byte_count) != NULL ||
        !henka_ui_float_is_finite(scale) || scale <= 0.0f ||
        scale > HENKA_UI_MAX_SCALE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (context->font_profile != NULL)
    {
        return henka_ui_measure_font_text_byte_offsets_x(
            context, text, text_byte_count, byte_offsets,
            byte_offset_count, scale, out_x_positions);
    }
    for (index = 0U; index < byte_offset_count; ++index)
    {
        if (byte_offsets[index] > text_byte_count ||
            (index > 0U && byte_offsets[index] < byte_offsets[index - 1U]) ||
            (byte_offsets[index] < text_byte_count &&
             (((unsigned char)text[byte_offsets[index]] & 0xc0U) == 0x80U)))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    while (offset_index < byte_offset_count && byte_offsets[offset_index] == 0U)
    {
        ++offset_index;
    }
    for (byte_index = 0U; byte_index < text_byte_count; ++byte_index)
    {
        if (henka_ui_find_glyph(text[byte_index]) != NULL)
        {
            cursor_x += 6.0 * (double)scale;
        }
        while (offset_index < byte_offset_count &&
            byte_offsets[offset_index] == byte_index + 1U)
        {
            out_x_positions[offset_index] = (float)cursor_x;
            ++offset_index;
        }
    }
    if (offset_index != byte_offset_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

henka_result henka_ui_measure_text_byte_offset_x_for_context(
    const henka_ui_context* context,
    const char* text,
    size_t text_byte_count,
    size_t byte_offset,
    float scale,
    float* out_x)
{
    float position = 0.0f;
    henka_result result;
    if (out_x == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_x = 0.0f;
    result = henka_ui_measure_text_byte_offsets_x_for_context(
        context, text, text_byte_count, &byte_offset, 1U, scale, &position);
    if (result == HENKA_SUCCESS)
    {
        *out_x = position;
    }
    return result;
}

henka_result henka_ui_panel_with_border_mask(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* title,
    unsigned int border_mask)
{
    henka_ui_draw_checkpoint checkpoint;
    henka_ui_rect header_bounds = {0};
    henka_result result;

    if ((border_mask & ~(unsigned int)HENKA_UI_BORDER_ALL) != 0U ||
        context == NULL || title == NULL || !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    if (henka_ui_rect_contains(bounds, context->mouse_position))
    {
        context->wants_mouse = true;
    }

    result = henka_ui_push_rect(context, bounds, g_ui_panel_fill);
    if (result == HENKA_SUCCESS)
    {
        header_bounds = (henka_ui_rect){bounds.x, bounds.y, bounds.width, 30.0f};
        result = henka_ui_push_rect(context, header_bounds, g_ui_panel_header_fill);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){bounds.x, bounds.y + header_bounds.height, bounds.width, 1.0f},
            g_ui_panel_separator);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_masked_border(
            context,
            bounds,
            1.0f,
            g_ui_panel_border,
            border_mask);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_text(
            context,
            bounds.x + 12.0f,
            bounds.y + 9.0f,
            1.25f,
            title,
            g_ui_heading_color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
    }
    return result;
}

henka_result henka_ui_panel(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* title)
{
    return henka_ui_panel_with_border_mask(
        context,
        bounds,
        title,
        HENKA_UI_BORDER_ALL);
}

henka_result henka_ui_viewport_frame_with_border_mask(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* title,
    unsigned int border_mask)
{
    henka_ui_draw_checkpoint checkpoint;
    henka_ui_rect header_bounds = {0};
    henka_result result;

    if ((border_mask & ~(unsigned int)HENKA_UI_BORDER_ALL) != 0U ||
        context == NULL || title == NULL || !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    header_bounds = (henka_ui_rect){bounds.x, bounds.y, bounds.width, 30.0f};
    result = henka_ui_push_rect(context, header_bounds, g_ui_panel_header_fill);
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){bounds.x, bounds.y + header_bounds.height, bounds.width, 1.0f},
            g_ui_panel_separator);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_masked_border(
            context,
            bounds,
            1.0f,
            g_ui_panel_border,
            border_mask);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_text(
            context,
            bounds.x + 12.0f,
            bounds.y + 9.0f,
            1.25f,
            title,
            g_ui_heading_color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
    }
    return result;
}

henka_result henka_ui_viewport_frame(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* title)
{
    return henka_ui_viewport_frame_with_border_mask(
        context,
        bounds,
        title,
        HENKA_UI_BORDER_ALL);
}

henka_result henka_ui_heading(
    henka_ui_context* context,
    float x,
    float y,
    float scale,
    const char* text)
{
    if (context == NULL || text == NULL || !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }
    return henka_ui_draw_text(context, x, y, scale, text, g_ui_heading_color);
}

henka_result henka_ui_label_colored(
    henka_ui_context* context,
    float x,
    float y,
    float scale,
    const char* text,
    henka_ui_semantic_color color)
{
    if (context == NULL || text == NULL || !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }
    return henka_ui_draw_text(
        context,
        x,
        y,
        scale,
        text,
        henka_ui_semantic_color_to_vec4(context, color));
}

henka_result henka_ui_label(henka_ui_context* context, float x, float y, float scale, const char* text)
{
    return henka_ui_label_colored(context, x, y, scale, text, HENKA_UI_COLOR_NORMAL);
}
henka_result henka_ui_value_row_colored(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* label,
    const char* value,
    henka_ui_semantic_color label_color,
    henka_ui_semantic_color value_color)
{
    char label_buffer[48];
    char value_buffer[256];
    henka_ui_draw_checkpoint checkpoint;
    bool multiline;
    float available_lines;
    float effective_scale;
    float label_x;
    float value_x;
    henka_result result;
    henka_ui_rect value_bounds;
    size_t label_characters;
    size_t value_characters;
    size_t value_lines;

    if (context == NULL || label == NULL || value == NULL ||
        !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);

    multiline = bounds.height > 28.0f;
    effective_scale = 1.0f;
    if (multiline)
    {
        value_bounds = (henka_ui_rect){
            bounds.x + 4.0f,
            bounds.y + 16.0f,
            bounds.width - 8.0f,
            bounds.height - 18.0f};
    }
    else
    {
        value_bounds = (henka_ui_rect){
            bounds.x + bounds.width * 0.38f,
            bounds.y + 2.0f,
            bounds.width - bounds.width * 0.38f - 4.0f,
            bounds.height - 4.0f};
    }

    result = henka_ui_push_rect(context, bounds, g_ui_row_fill);
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x,
                bounds.y + bounds.height - 1.0f,
                bounds.width,
                1.0f},
            g_ui_panel_separator);
    }
    if (result == HENKA_SUCCESS &&
        value_bounds.width > 0.0f &&
        value_bounds.height > 0.0f)
    {
        result = henka_ui_push_rect(
            context,
            value_bounds,
            g_ui_value_fill);
    }
    if (result == HENKA_SUCCESS &&
        value_bounds.width > 0.0f &&
        value_bounds.height > 0.0f)
    {
        result = henka_ui_push_border(
            context,
            value_bounds,
            1.0f,
            g_ui_panel_border);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return result;
    }

    if (context->font_profile != NULL)
    {
        const float font_label_x = bounds.x + 8.0f;
        const float font_value_x = multiline ? bounds.x + 8.0f : value_bounds.x + 6.0f;
        const float font_label_width = multiline ? bounds.width - 16.0f : bounds.width * 0.34f;
        const float font_value_width = multiline
            ? bounds.width - 16.0f
            : (value_bounds.width > 12.0f ? value_bounds.width - 12.0f : 12.0f);
        size_t max_value_lines = 1U;

        if (multiline)
        {
            int measured_width = 0;
            int measured_line_height = 0;
            float font_available_lines;
            if (henka_ui_measure_text_for_context(
                    context, "M", 1.0f,
                    &measured_width, &measured_line_height) != HENKA_SUCCESS ||
                measured_width <= 0 || measured_line_height <= 0)
            {
                henka_ui_restore_checkpoint(context, &checkpoint);
                return HENKA_ERROR_ASSET_SOURCE;
            }
            font_available_lines = floorf(
                (bounds.height - 20.0f) / (float)measured_line_height);
            if (font_available_lines >= 1.0f)
            {
                max_value_lines = font_available_lines >= (float)HENKA_UI_TEXT_MAX_BYTES
                    ? HENKA_UI_TEXT_MAX_BYTES
                    : (size_t)font_available_lines;
            }
        }

        result = henka_ui_draw_font_text_limited(
            context,
            font_label_x,
            bounds.y + (multiline ? 4.0f : 6.0f),
            1.0f,
            label,
            henka_ui_semantic_color_to_vec4(context, label_color),
            font_label_width,
            1U);
        if (result == HENKA_SUCCESS)
        {
            result = henka_ui_draw_font_text_limited(
                context,
                font_value_x,
                bounds.y + (multiline ? 18.0f : 6.0f),
                1.0f,
                value,
                henka_ui_semantic_color_to_vec4(context, value_color),
                font_value_width,
                max_value_lines);
        }
        if (result != HENKA_SUCCESS)
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
        }
        return result;
    }

    /* Character-count fitting below is used only by the fixed-cell bitmap fallback. */
    if (multiline)
    {
        label_characters = henka_ui_clamped_character_count(
            bounds.width - 16.0f,
            6.0f * effective_scale,
            1U,
            sizeof(label_buffer) - 1U);
        value_characters = henka_ui_clamped_character_count(
            value_bounds.width > 12.0f
                ? value_bounds.width - 12.0f
                : 12.0f,
            6.0f * effective_scale,
            1U,
            sizeof(value_buffer) - 1U);
        available_lines = floorf(
            (bounds.height - 20.0f) /
            (8.0f * effective_scale));
        if (available_lines < 1.0f)
        {
            value_lines = 1U;
        }
        else if (available_lines >= (float)sizeof(value_buffer))
        {
            value_lines = sizeof(value_buffer) - 1U;
        }
        else
        {
            value_lines = (size_t)available_lines;
        }
    }
    else
    {
        label_characters = henka_ui_clamped_character_count(
            bounds.width * 0.34f,
            6.0f,
            6U,
            sizeof(label_buffer) - 1U);
        value_characters = henka_ui_clamped_character_count(
            value_bounds.width > 12.0f
                ? value_bounds.width - 12.0f
                : 12.0f,
            6.0f,
            8U,
            sizeof(value_buffer) - 1U);
        value_lines = 1U;
    }

    henka_ui_copy_fit_text_bitmap_fallback(
        label,
        label_buffer,
        sizeof(label_buffer),
        label_characters);

    if (multiline)
    {
        henka_ui_copy_fit_multiline_text_bitmap_fallback(
            value,
            value_buffer,
            sizeof(value_buffer),
            value_characters,
            value_lines);
    }
    else
    {
        henka_ui_copy_fit_text_bitmap_fallback(
            value,
            value_buffer,
            sizeof(value_buffer),
            value_characters);
    }

    label_x = bounds.x + 8.0f;
    value_x = multiline ? bounds.x + 8.0f : value_bounds.x + 6.0f;

    result = henka_ui_draw_text(
        context,
        label_x,
        bounds.y + (multiline ? 4.0f : 6.0f),
        1.0f,
        label_buffer,
        henka_ui_semantic_color_to_vec4(context, label_color));

    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_text(
            context,
            value_x,
            bounds.y + (multiline ? 18.0f : 6.0f),
            1.0f,
            value_buffer,
            henka_ui_semantic_color_to_vec4(context, value_color));
    }

    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
    }
    return result;
}

henka_result henka_ui_value_row(henka_ui_context* context, henka_ui_rect bounds, const char* label, const char* value)
{
    return henka_ui_value_row_colored(
        context,
        bounds,
        label,
        value,
        HENKA_UI_COLOR_INFO,
        HENKA_UI_COLOR_NORMAL);
}
henka_result henka_ui_overlay_hint(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* primary_text,
    const char* secondary_text)
{
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;

    if (context == NULL || primary_text == NULL || secondary_text == NULL ||
        !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    result = henka_ui_push_rect(context, bounds, g_ui_hint_fill);
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_border(context, bounds, 1.0f, g_ui_hint_border);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text(
            context,
            bounds,
            10.0f,
            bounds.y + 8.0f,
            1.0f,
            primary_text,
            g_ui_text_color);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text(
            context,
            bounds,
            10.0f,
            bounds.y + 24.0f,
            1.0f,
            secondary_text,
            g_ui_muted_text_color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
    }
    return result;
}

typedef struct henka_ui_overlay_values_layout
{
    float width,height,gap;
    size_t rows_per_column;
    bool stacked;
} henka_ui_overlay_values_layout;

static bool henka_ui_overlay_values_fit(henka_ui_rect available,size_t count,float width,float height,
    bool stacked,henka_ui_overlay_values_layout* out)
{
    const float gap=4.0f;
    if (!(width>0.0f && height>0.0f) || width>available.width || height>available.height) return false;
    const double row_capacity=floor(((double)available.height+gap)/(height+gap));
    if (!(row_capacity>=1.0)) return false;
    const size_t rows=row_capacity>=(double)count?count:(size_t)row_capacity;
    const size_t columns=1U+(count-1U)/rows;
    if ((double)columns*width+(double)(columns-1U)*gap>(double)available.width) return false;
    *out=(henka_ui_overlay_values_layout){width,height,gap,rows,stacked};
    return true;
}

henka_result henka_ui_overlay_values_with_reserve(henka_ui_context* context,
    henka_ui_rect available,const henka_ui_overlay_value* values,size_t count,
    float minimum_value_width)
{
    if (!context || !context->frame_active || !henka_ui_rect_is_finite(available) ||
        available.width<=0.0f || available.height<=0.0f || (count && !values) ||
        !isfinite(minimum_value_width) || minimum_value_width<0.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (!count) return HENKA_SUCCESS;
    henka_vec2 logical={0};
    if (henka_ui_framebuffer_to_logical(context,(henka_vec2){(float)context->framebuffer_width,
            (float)context->framebuffer_height},&logical)!=HENKA_SUCCESS ||
        available.x<0.0f || available.y<0.0f || available.x+available.width>logical.x ||
        available.y+available.height>logical.y) return HENKA_ERROR_LIMIT;
    float max_label=0.0f,max_value=0.0f,line_height=0.0f;
    for (size_t i=0U;i<count;++i)
    {
        int lw=0,lh=0,vw=0,vh=0;
        if (!values[i].label || !*values[i].label || !values[i].value || !*values[i].value ||
            strpbrk(values[i].label,"\r\n\t") || strpbrk(values[i].value,"\r\n\t"))
            return HENKA_ERROR_INVALID_ARGUMENT;
        henka_result result=henka_ui_measure_text_for_context(context,values[i].label,1.0f,&lw,&lh);
        if (result==HENKA_SUCCESS) result=henka_ui_measure_text_for_context(context,values[i].value,1.0f,&vw,&vh);
        if (result!=HENKA_SUCCESS) return result;
        if (lw<=0 || lh<=0 || vw<=0 || vh<=0) return HENKA_ERROR_ASSET_SOURCE;
        max_label=fmaxf(max_label,(float)lw);max_value=fmaxf(max_value,(float)vw);
        line_height=fmaxf(line_height,(float)(lh>vh?lh:vh));
    }
    const float pad_x=8.0f,pad_y=4.0f;
    henka_ui_overlay_values_layout layout={0};
    /* Compact measured columns first; a genuinely wide label can use a
     * stacked row without changing the preferred font scale. */
    const float reserved_value=fmaxf(max_value,minimum_value_width);
    if (!henka_ui_overlay_values_fit(available,count,max_label+reserved_value+3.0f*pad_x,
            line_height+2.0f*pad_y,false,&layout) &&
        !henka_ui_overlay_values_fit(available,count,fmaxf(max_label,reserved_value)+2.0f*pad_x,
            2.0f*line_height+3.0f*pad_y,true,&layout) &&
        !henka_ui_overlay_values_fit(available,count,max_label+max_value+3.0f*pad_x,
            line_height+2.0f*pad_y,false,&layout) &&
        !henka_ui_overlay_values_fit(available,count,fmaxf(max_label,max_value)+2.0f*pad_x,
            2.0f*line_height+3.0f*pad_y,true,&layout))
        return HENKA_ERROR_LIMIT;
    henka_ui_draw_checkpoint checkpoint;
    henka_ui_capture_checkpoint(context,&checkpoint);
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0U;result==HENKA_SUCCESS && i<count;++i)
    {
        const size_t column=i/layout.rows_per_column,row=i%layout.rows_per_column;
        const henka_ui_rect rect={available.x+(float)column*(layout.width+layout.gap),
            available.y+(float)row*(layout.height+layout.gap),layout.width,layout.height};
        /* Rounding at the last column/row must not overflow the admitted region. */
        if (!henka_ui_rect_is_finite(rect) || rect.x+rect.width>available.x+available.width+.001f ||
            rect.y+rect.height>available.y+available.height+.001f)
        { result=HENKA_ERROR_LIMIT;break; }
        result=henka_ui_push_rect(context,rect,g_ui_hint_fill);
        if (result==HENKA_SUCCESS) result=henka_ui_push_border(context,rect,1.0f,g_ui_hint_border);
        if (result==HENKA_SUCCESS) result=henka_ui_draw_text(context,rect.x+pad_x,rect.y+pad_y,
            1.0f,values[i].label,g_ui_muted_text_color);
        if (result==HENKA_SUCCESS)
            result=henka_ui_draw_text(context,rect.x+(layout.stacked?pad_x:max_label+2.0f*pad_x),
                rect.y+(layout.stacked?line_height+2.0f*pad_y:pad_y),1.0f,values[i].value,g_ui_text_color);
    }
    if (result!=HENKA_SUCCESS) henka_ui_restore_checkpoint(context,&checkpoint);
    return result;
}

henka_result henka_ui_overlay_values(henka_ui_context* context,henka_ui_rect available,
    const henka_ui_overlay_value* values,size_t count)
{
    return henka_ui_overlay_values_with_reserve(context,available,values,count,0.0f);
}

bool henka_ui_button(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label)
{
    return henka_ui_button_internal(
        context,
        id,
        bounds,
        label,
        g_ui_button_fill,
        g_ui_button_hover,
        g_ui_button_active,
        g_ui_panel_border,
        g_ui_heading_color,
        false, false);
}

bool henka_ui_primary_button(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label)
{
    return henka_ui_button_internal(
        context,
        id,
        bounds,
        label,
        g_ui_primary_fill,
        g_ui_primary_hover,
        g_ui_primary_active,
        g_ui_panel_border,
        g_ui_heading_color,
        true, false);
}

bool henka_ui_navigation_button(henka_ui_context* context, const char* id, henka_ui_rect bounds, const char* label)
{
    return henka_ui_button_internal(
        context,
        id,
        bounds,
        label,
        g_ui_button_fill,
        g_ui_button_hover,
        g_ui_button_active,
        g_ui_panel_border,
        g_ui_heading_color,
        false, true);
}

static bool henka_ui_selectable_internal(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* label,
    bool selected,
    bool keyboard_navigation)
{
    bool active;
    bool clicked;
    bool focused = false;
    bool keyboard_clicked = false;
    bool had_active;
    bool hot;
    bool owns_active;
    bool pressed;
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;
    henka_vec4 fill_color;

    if (context == NULL || id == NULL || label == NULL ||
        !context->frame_active || !henka_ui_id_is_valid(id))
    {
        return false;
    }
    if (!context->visible)
    {
        return false;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    if (keyboard_navigation)
    {
        if (!henka_ui_register_navigation_id(context, id))
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return false;
        }
        focused = henka_ui_focused_navigation_id_equals(context, id);
        keyboard_clicked = henka_ui_navigation_enter_activates(context, focused);
    }
    hot = henka_ui_control_is_hot(context, bounds);
    pressed = hot && context->mouse_left_pressed;
    had_active = henka_ui_active_id_equals(context, id);
    owns_active = had_active || pressed;
    active = context->mouse_left_down && owns_active;
    clicked = (hot && context->mouse_left_released && owns_active) || keyboard_clicked;

    fill_color = active ? g_ui_button_active :
        (selected ? (hot ? g_ui_selected_hover : g_ui_selected_fill) :
            (hot ? g_ui_button_hover : g_ui_row_fill));
    result = henka_ui_push_rect(context, bounds, fill_color);
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x,
                bounds.y + bounds.height - 1.0f,
                bounds.width,
                1.0f},
            g_ui_panel_separator);
    }
    if (result == HENKA_SUCCESS && selected)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x,
                bounds.y + 2.0f,
                3.0f,
                bounds.height - 4.0f},
            g_ui_heading_color);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text_centered(
            context,
            bounds,
            selected ? 12.0f : 10.0f,
            1.0f,
            label,
            selected ? g_ui_text_color : g_ui_muted_text_color);
    }
    if (result == HENKA_SUCCESS && focused)
    {
        result = henka_ui_push_border(context, bounds, 2.0f, g_ui_heading_color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return false;
    }

    if (pressed && (!henka_ui_set_active_id(context, id) ||
        (keyboard_navigation && !henka_ui_navigation_focus_from_pointer(context, id))))
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return false;
    }
    if (context->mouse_left_released && owns_active)
    {
        henka_ui_clear_active_id(context);
    }
    if (keyboard_clicked)
    {
        context->consumed_navigation_mask |= HENKA_UI_NAVIGATION_ENTER;
    }
    return clicked;
}

bool henka_ui_selectable(
    henka_ui_context* context, const char* id, henka_ui_rect bounds,
    const char* label, bool selected)
{
    return henka_ui_selectable_internal(context, id, bounds, label, selected, false);
}

bool henka_ui_navigation_selectable(
    henka_ui_context* context, const char* id, henka_ui_rect bounds,
    const char* label, bool selected)
{
    return henka_ui_selectable_internal(context, id, bounds, label, selected, true);
}

bool henka_ui_tab(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* label,
    bool selected)
{
    bool active;
    bool clicked;
    bool had_active;
    bool hot;
    bool owns_active;
    bool pressed;
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;
    henka_vec4 border_color;
    henka_vec4 fill_color;

    if (context == NULL || id == NULL || label == NULL ||
        !context->frame_active || !henka_ui_id_is_valid(id))
    {
        return false;
    }
    if (!context->visible)
    {
        return false;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    hot = henka_ui_control_is_hot(context, bounds);
    pressed = hot && context->mouse_left_pressed;
    had_active = henka_ui_active_id_equals(context, id);
    owns_active = had_active || pressed;
    active = context->mouse_left_down && owns_active;
    clicked = hot && context->mouse_left_released && owns_active;

    fill_color = active
        ? g_ui_primary_active
        : (selected
            ? g_ui_tab_active
            : (hot ? g_ui_tab_hover : g_ui_tab_fill));

    border_color =
        selected || hot || active
            ? g_ui_heading_color
            : g_ui_panel_border;

    result = henka_ui_push_rect(context, bounds, fill_color);
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_border(
            context,
            bounds,
            1.0f,
            border_color);
    }
    if (result == HENKA_SUCCESS &&
        selected &&
        bounds.width > 12.0f &&
        bounds.height >= 3.0f)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x + 6.0f,
                bounds.y + bounds.height - 3.0f,
                bounds.width - 12.0f,
                2.0f},
            g_ui_heading_color);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text_centered(
            context,
            bounds,
            HENKA_UI_TAB_TEXT_HORIZONTAL_PADDING,
            1.0f,
            label,
            selected ? g_ui_text_color : g_ui_muted_text_color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return false;
    }

    if (pressed && !henka_ui_set_active_id(context, id))
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return false;
    }
    if (context->mouse_left_released && owns_active)
    {
        henka_ui_clear_active_id(context);
    }
    return clicked;
}

#define HENKA_UI_SEGMENTED_MAX_OPTIONS 16U

static henka_result henka_ui_segment_internal(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* label,
    bool selected,
    bool* out_clicked)
{
    bool active;
    bool clicked;
    bool focused;
    bool had_active;
    bool hot;
    bool owns_active;
    bool pressed;
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;
    henka_vec4 fill_color;
    float text_padding_x;
    int measured_text_width;
    int measured_text_height;

    if (out_clicked != NULL)
    {
        *out_clicked = false;
    }

    if (context == NULL ||
        id == NULL ||
        label == NULL ||
        out_clicked == NULL ||
        !context->frame_active ||
        !henka_ui_id_is_valid(id) ||
        id[0] == '\0' ||
        !henka_ui_rect_is_finite(bounds) ||
        bounds.width <= 0.0f ||
        bounds.height <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);

    if (!henka_ui_register_navigation_id(context, id))
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    hot = henka_ui_control_is_hot(context, bounds);
    focused = henka_ui_focused_navigation_id_equals(context, id);
    pressed = hot && context->mouse_left_pressed;
    had_active = henka_ui_active_id_equals(context, id);
    owns_active = had_active || pressed;
    active = context->mouse_left_down && owns_active;
    clicked = hot && context->mouse_left_released && owns_active;

    result = henka_ui_measure_text_for_context(
        context,
        label,
        1.0f,
        &measured_text_width,
        &measured_text_height);
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return result;
    }
    (void)measured_text_height;

    text_padding_x = HENKA_UI_TEXT_FIELD_HORIZONTAL_PADDING;
    if ((double)measured_text_width + (double)text_padding_x * 2.0 >
        (double)bounds.width)
    {
        text_padding_x =
            (bounds.width - (float)measured_text_width - 1.0f) * 0.5f;
        if (text_padding_x < 0.5f)
        {
            text_padding_x = 0.5f;
        }
        if (text_padding_x > HENKA_UI_TEXT_FIELD_HORIZONTAL_PADDING)
        {
            text_padding_x = HENKA_UI_TEXT_FIELD_HORIZONTAL_PADDING;
        }
    }

    fill_color = active
        ? g_ui_primary_active
        : (hot
            ? g_ui_tab_hover
            : (selected ? g_ui_button_fill : g_ui_value_fill));

    result = henka_ui_push_rect(context, bounds, fill_color);

    if (result == HENKA_SUCCESS && selected)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x + 4.0f,
                bounds.y + bounds.height - 3.0f,
                bounds.width - 8.0f,
                2.0f},
            g_ui_heading_color);
    }

    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text_centered(
            context,
            bounds,
            text_padding_x,
            1.0f,
            label,
            selected ? g_ui_text_color : g_ui_muted_text_color);
    }

    if (result == HENKA_SUCCESS && focused)
    {
        result = henka_ui_push_border(
            context,
            bounds,
            1.0f,
            g_ui_heading_color);
    }

    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return result;
    }

    if (pressed &&
        (!henka_ui_set_active_id(context, id) ||
         !henka_ui_navigation_focus_from_pointer(context, id)))
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (context->mouse_left_released && owns_active)
    {
        henka_ui_clear_active_id(context);
    }

    *out_clicked = clicked;
    return HENKA_SUCCESS;
}

henka_result henka_ui_segmented_select(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* const* labels,
    size_t option_count,
    size_t* selected_index,
    bool* out_changed)
{
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;
    size_t id_length;
    size_t index;
    size_t requested_index;
    float segment_width;
    bool had_focused_navigation_id;
    char initial_focused_navigation_id[HENKA_UI_MAX_ID_BYTES + 1U];

    if (out_changed != NULL)
    {
        *out_changed = false;
    }

    if (context == NULL ||
        id == NULL ||
        labels == NULL ||
        selected_index == NULL ||
        out_changed == NULL ||
        !context->frame_active ||
        !henka_ui_rect_is_finite(bounds) ||
        bounds.width <= 0.0f ||
        bounds.height <= 0.0f ||
        option_count < 2U ||
        option_count > HENKA_UI_SEGMENTED_MAX_OPTIONS ||
        *selected_index > option_count ||
        !henka_checked_c_string_length(
            id,
            HENKA_UI_MAX_ID_BYTES - 4U,
            &id_length) ||
        id_length == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < option_count; ++index)
    {
        size_t label_length;

        if (labels[index] == NULL ||
            !henka_checked_c_string_length(
                labels[index],
                HENKA_UI_TEXT_MAX_BYTES,
                &label_length) ||
            label_length == 0U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }

    segment_width = bounds.width / (float)option_count;
    if (!henka_ui_float_is_finite(segment_width) ||
        segment_width <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    requested_index = *selected_index;
    had_focused_navigation_id = context->navigation_enrollment_enabled &&
        context->focused_navigation_id_set;
    initial_focused_navigation_id[0] = '\0';
    if (had_focused_navigation_id)
    {
        size_t focused_id_length;

        if (!henka_checked_c_string_length(
                context->focused_navigation_id,
                HENKA_UI_MAX_ID_BYTES,
                &focused_id_length))
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        memcpy(
            initial_focused_navigation_id,
            context->focused_navigation_id,
            focused_id_length + 1U);
    }

    for (index = 0U; index < option_count; ++index)
    {
        bool clicked;
        char segment_id[HENKA_UI_MAX_ID_BYTES + 1U];
        henka_ui_rect segment_bounds;
        const int id_result = snprintf(
            segment_id,
            sizeof(segment_id),
            "%s.%u",
            id,
            (unsigned int)index);

        if (id_result < 0 ||
            (size_t)id_result >= sizeof(segment_id))
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }

        segment_bounds.x =
            bounds.x + segment_width * (float)index;
        segment_bounds.y = bounds.y;
        segment_bounds.width =
            index + 1U == option_count
                ? bounds.x + bounds.width - segment_bounds.x
                : segment_width;
        segment_bounds.height = bounds.height;

        result = henka_ui_segment_internal(
            context,
            segment_id,
            segment_bounds,
            labels[index],
            index == *selected_index,
            &clicked);

        if (result != HENKA_SUCCESS)
        {
            henka_ui_restore_checkpoint(context, &checkpoint);
            return result;
        }

        if (clicked)
        {
            requested_index = index;
        }

        if (had_focused_navigation_id &&
            strcmp(initial_focused_navigation_id, segment_id) == 0)
        {
            size_t keyboard_target_index = index;

            if (context->navigation_enter_pressed)
            {
                requested_index = index;
                context->consumed_navigation_mask |=
                    HENKA_UI_NAVIGATION_ENTER;
            }
            else if (context->navigation_left_pressed ||
                     context->navigation_right_pressed)
            {
                if (context->navigation_left_pressed)
                {
                    context->consumed_navigation_mask |=
                        HENKA_UI_NAVIGATION_LEFT;
                    if (index > 0U)
                    {
                        keyboard_target_index = index - 1U;
                    }
                }
                if (context->navigation_right_pressed)
                {
                    context->consumed_navigation_mask |=
                        HENKA_UI_NAVIGATION_RIGHT;
                    if (index + 1U < option_count)
                    {
                        keyboard_target_index = index + 1U;
                    }
                }

                if (keyboard_target_index != index)
                {
                    char target_segment_id[
                        HENKA_UI_MAX_ID_BYTES + 1U];
                    const int target_id_result = snprintf(
                        target_segment_id,
                        sizeof(target_segment_id),
                        "%s.%u",
                        id,
                        (unsigned int)keyboard_target_index);

                    if (target_id_result < 0 ||
                        (size_t)target_id_result >=
                            sizeof(target_segment_id) ||
                        !henka_ui_set_focused_navigation_id(
                            context,
                            target_segment_id))
                    {
                        henka_ui_restore_checkpoint(context, &checkpoint);
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    }

                    requested_index = keyboard_target_index;
                }
            }
        }

        if (index > 0U)
        {
            result = henka_ui_push_rect(
                context,
                (henka_ui_rect){
                    segment_bounds.x,
                    bounds.y + 4.0f,
                    1.0f,
                    bounds.height - 8.0f},
                g_ui_panel_separator);

            if (result != HENKA_SUCCESS)
            {
                henka_ui_restore_checkpoint(context, &checkpoint);
                return result;
            }
        }
    }

    result = henka_ui_push_border(
        context,
        bounds,
        1.0f,
        g_ui_panel_border);

    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return result;
    }

    if (requested_index != *selected_index)
    {
        *selected_index = requested_index;
        *out_changed = true;
    }

    return HENKA_SUCCESS;
}
bool henka_ui_toggle(
    henka_ui_context* context,
    const char* id,
    henka_ui_rect bounds,
    const char* label,
    bool* value)
{
    bool active;
    bool clicked;
    bool displayed_value;
    bool had_active;
    bool hot;
    bool owns_active;
    bool pressed;
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;
    henka_ui_rect knob_bounds;
    henka_ui_rect track_bounds;
    henka_ui_rect label_bounds;

    if (context == NULL || id == NULL || label == NULL || value == NULL ||
        !context->frame_active || !henka_ui_id_is_valid(id))
    {
        return false;
    }
    if (!context->visible)
    {
        return false;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    hot = henka_ui_control_is_hot(context, bounds);
    pressed = hot && context->mouse_left_pressed;
    had_active = henka_ui_active_id_equals(context, id);
    owns_active = had_active || pressed;
    active = context->mouse_left_down && owns_active;
    clicked = hot && context->mouse_left_released && owns_active;
    displayed_value = clicked ? !*value : *value;

    result = henka_ui_push_rect(
        context,
        bounds,
        active
            ? g_ui_button_active
            : (hot ? g_ui_button_hover : g_ui_row_fill));

    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x,
                bounds.y + bounds.height - 1.0f,
                bounds.width,
                1.0f},
            g_ui_panel_separator);
    }

    track_bounds = (henka_ui_rect){
        bounds.x + bounds.width - 42.0f,
        bounds.y + (bounds.height - 16.0f) * 0.5f,
        32.0f,
        16.0f};

    knob_bounds = (henka_ui_rect){
        displayed_value
            ? track_bounds.x + track_bounds.width - 14.0f
            : track_bounds.x + 2.0f,
        track_bounds.y + 2.0f,
        12.0f,
        12.0f};

    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            track_bounds,
            displayed_value ? g_ui_toggle_on : g_ui_button_fill);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_border(
            context,
            track_bounds,
            1.0f,
            displayed_value || hot
                ? g_ui_heading_color
                : g_ui_panel_border);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            knob_bounds,
            displayed_value ? g_ui_text_color : g_ui_muted_text_color);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_border(
            context,
            knob_bounds,
            1.0f,
            g_ui_panel_border);
    }

    label_bounds = (henka_ui_rect){
        bounds.x,
        bounds.y,
        (bounds.width > 64.0f ? bounds.width - 64.0f : 24.0f) + 20.0f,
        bounds.height};

    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text_centered(
            context,
            label_bounds,
            10.0f,
            1.0f,
            label,
            displayed_value ? g_ui_text_color : g_ui_muted_text_color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return false;
    }

    if (pressed && !henka_ui_set_active_id(context, id))
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
        return false;
    }
    if (context->mouse_left_released && owns_active)
    {
        henka_ui_clear_active_id(context);
    }
    if (clicked)
    {
        *value = displayed_value;
    }
    return clicked;
}

henka_result henka_ui_status_chip(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const char* label,
    bool warning)
{
    henka_ui_draw_checkpoint checkpoint;
    henka_result result;

    if (context == NULL || label == NULL || !context->frame_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!context->visible)
    {
        return HENKA_SUCCESS;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    result = henka_ui_push_rect(
        context,
        bounds,
        warning ? g_ui_status_warning_fill : g_ui_status_fill);
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_push_rect(
            context,
            (henka_ui_rect){
                bounds.x,
                bounds.y,
                3.0f,
                bounds.height},
            warning ? g_ui_semantic_warning : g_ui_semantic_success);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_ui_draw_fit_text(
            context,
            bounds,
            9.0f,
            bounds.y + 5.0f,
            1.0f,
            label,
            g_ui_text_color);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_ui_restore_checkpoint(context, &checkpoint);
    }
    return result;
}

/* Game-facing dialogue uses the same measured wrap, navigation and pointer
 * ownership as the other native controls. Only presentation paging lives
 * here; all branch/cancel effects are authoritative henka_dialogue events. */
typedef struct henka_ui_dialogue_layout
{
    char speaker[HENKA_UI_TEXT_MAX_BYTES + 1U];
    char body[HENKA_UI_TEXT_MAX_BYTES + 1U];
    size_t speaker_lines;
    size_t body_lines;
    size_t row_count;
    const size_t* choice_indices;
    size_t choice_count;
    const henka_ui_dialogue_summary* summary;
    size_t summary_rows;
    float line_height;
    float header_advance;
    float button_height;
    float width;
    float content_height;
    float page_content_height;
    size_t page_start;
    size_t page_end;
    size_t previous_start;
    size_t page_number;
    size_t page_count;
} henka_ui_dialogue_layout;

bool henka_ui_dialogue_captures_input(const henka_dialogue* dialogue)
{
    henka_dialogue_view view;
    return henka_dialogue_get_view(dialogue, &view) == HENKA_SUCCESS &&
        view.state == HENKA_DIALOGUE_ACTIVE;
}

void henka_ui_dialogue_reset(henka_ui_dialogue* widget, henka_ui_context* context)
{
    if (widget == NULL) return;
    widget->owner = NULL;
    widget->revision = 0U;
    widget->first_item = 0U;
    widget->active = false;
    widget->layout_ready = false;
    henka_free(widget->eligible_indices);
    widget->eligible_indices=NULL;
    widget->eligible_count=widget->eligible_capacity=0U;
    widget->eligible_snapshot_valid=false;widget->eligible_error=false;
    widget->summary_owner=NULL;widget->summary_revision=0U;widget->summary_available=false;
    /* Preserve the epoch, so a same-instance replacement cannot regain old
     * pointer ownership merely by reusing graph/revision IDs. */
    if (context != NULL)
    {
        henka_ui_reset_navigation_focus(context);
        henka_ui_clear_active_id(context);
        henka_ui_clear_focused_text_id(context);
    }
}

static bool henka_ui_dialogue_line(const char* wrapped, size_t line_index, char* out)
{
    const char* end;
    size_t bytes;
    while (line_index > 0U)
    {
        wrapped = strchr(wrapped, '\n');
        if (wrapped == NULL) return false;
        ++wrapped;
        --line_index;
    }
    end = strchr(wrapped, '\n');
    bytes = end != NULL ? (size_t)(end - wrapped) : strlen(wrapped);
    if (bytes > HENKA_UI_TEXT_MAX_BYTES) return false;
    memcpy(out, wrapped, bytes);
    out[bytes] = '\0';
    return true;
}

/* Keep currency/sign presentation identical in the inline fallback and
 * measured two-column view. The label/value pair remains read-only. */
static henka_result henka_ui_dialogue_summary_value(
    const henka_ui_dialogue_summary* summary,
    const henka_ui_dialogue_summary_row* item,
    char* value,size_t capacity)
{
    if(!item->label || !item->value)return HENKA_ERROR_INVALID_ARGUMENT;
    const char* prefix=summary->prefix?summary->prefix:"";
    const int written=item->value[0]=='-'
        ? snprintf(value,capacity,"-%s%s",prefix,item->value+1U)
        : snprintf(value,capacity,"%s%s",prefix,item->value);
    return written<0 || (size_t)written>=capacity ? HENKA_ERROR_LIMIT : HENKA_SUCCESS;
}

static henka_result henka_ui_dialogue_row(
    const henka_ui_context* context,
    const henka_ui_dialogue_layout* layout,
    const henka_dialogue_node* node,
    size_t row,
    char* text,
    float* out_height,
    bool* out_choice)
{
    size_t lines;
    int measured_width;
    int measured_height;
    henka_result result;

    const size_t body_rows=layout->speaker_lines+layout->body_lines;
    *out_choice=row>=body_rows+layout->summary_rows;
    if(row<body_rows)
    {
        const bool speaker=row<layout->speaker_lines;
        if(!henka_ui_dialogue_line(speaker?layout->speaker:layout->body,
            speaker?row:row-layout->speaker_lines,text))return HENKA_ERROR_INVALID_STATE;
        *out_height=layout->line_height;
        return HENKA_SUCCESS;
    }
    if(!*out_choice)
    {
        const henka_ui_dialogue_summary* summary=layout->summary;
        const size_t index=row-body_rows;
        char source[HENKA_UI_TEXT_MAX_BYTES+1U];
        int written=0;
        if(index==0U)written=snprintf(source,sizeof(source),"%s",summary->title);
        else if(!summary->available)written=snprintf(source,sizeof(source),"Summary unavailable");
        else
        {
            const henka_ui_dialogue_summary_row* item=&summary->rows[index-1U];
            char value[HENKA_UI_TEXT_MAX_BYTES+1U];
            result=henka_ui_dialogue_summary_value(summary,item,value,sizeof(value));
            if(result!=HENKA_SUCCESS)return result;
            written=snprintf(source,sizeof(source),"%s: %s",item->label,value);
        }
        if(written<0 || (size_t)written>=sizeof(source))return HENKA_ERROR_LIMIT;
        result=henka_ui_wrap_text(context,source,layout->width,text,HENKA_UI_TEXT_MAX_BYTES+1U,&lines);
        if(result!=HENKA_SUCCESS)return result;
        result=henka_ui_measure_text_for_context(context,text,1.0f,&measured_width,&measured_height);
        if(result!=HENKA_SUCCESS)return result;
        if((float)measured_width>layout->width)return HENKA_ERROR_LIMIT;
        *out_height=fmaxf(layout->line_height,(float)measured_height+4.0f);
        return HENKA_SUCCESS;
    }
    row-=body_rows+layout->summary_rows;
    if (row >= layout->choice_count) return HENKA_ERROR_INVALID_STATE;
    if(layout->choice_indices) row=layout->choice_indices[row];
    result = henka_ui_wrap_text(context, node->choices[row].label,
        layout->width - 2.0f * HENKA_UI_BUTTON_TEXT_HORIZONTAL_PADDING,
        text, HENKA_UI_TEXT_MAX_BYTES + 1U, &lines);
    if (result != HENKA_SUCCESS) return result;
    result = henka_ui_measure_text_for_context(context, text, 1.0f, &measured_width, &measured_height);
    if (result != HENKA_SUCCESS) return result;
    if ((float)measured_width > layout->width - 2.0f * HENKA_UI_BUTTON_TEXT_HORIZONTAL_PADDING)
        return HENKA_ERROR_LIMIT;
    *out_height = fmaxf(layout->button_height, (float)measured_height + 12.0f);
    return HENKA_SUCCESS;
}

static henka_result henka_ui_dialogue_prepare(
    const henka_ui_context* context,
    const henka_dialogue_node* node,
    henka_ui_rect bounds,
    size_t requested,const size_t* choice_indices,size_t choice_count,
    const henka_ui_dialogue_summary* summary,henka_ui_dialogue_layout* layout)
{
    const float gap = 4.0f;
    const float padding = 12.0f;
    char text[HENKA_UI_TEXT_MAX_BYTES + 1U];
    int text_width;
    int text_height;
    size_t row;
    size_t current_start = 0U;
    size_t previous = SIZE_MAX;
    size_t pages = 1U;
    float used = 0.0f;
    bool found = false;
    henka_result result;

    memset(layout, 0, sizeof(*layout));
    layout->previous_start = SIZE_MAX;
    layout->choice_indices=choice_indices;layout->choice_count=choice_count;
    layout->summary=summary;
    if(summary)
    {
        if(!summary->owner || !summary->revision || !summary->title || !*summary->title ||
            (summary->available && summary->row_count && !summary->rows))return HENKA_ERROR_INVALID_ARGUMENT;
        if(!henka_checked_size_add(1U,summary->available?summary->row_count:1U,&layout->summary_rows))
            return HENKA_ERROR_NUMERIC_RANGE;
    }
    if (!henka_ui_rect_is_finite(bounds) || bounds.width <= 2.0f * padding || bounds.height <= 0.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_ui_measure_text_for_context(context, "Cancel", 1.0f, &text_width, &text_height);
    if (result != HENKA_SUCCESS) return result;
    layout->line_height = (float)text_height + 4.0f;
    /* Shared panel header has a 30-logical-unit backing even with the
     * small bitmap fallback. Keep dialogue content out of that header. */
    layout->header_advance = fmaxf(30.0f, padding + layout->line_height);
    layout->button_height = fmaxf(28.0f, (float)text_height + 12.0f);
    layout->width = bounds.width - 2.0f * padding;
    /* Header, footer and at least one real readable choice must fit. */
    layout->content_height = bounds.height - padding - layout->button_height - layout->header_advance - 2.0f * gap;
    if (layout->width < 3.0f * ((float)text_width + 2.0f * HENKA_UI_BUTTON_TEXT_HORIZONTAL_PADDING) + 2.0f * gap ||
        layout->content_height < layout->button_height)
        return HENKA_ERROR_LIMIT;
    if (node->speaker[0] != '\0')
    {
        result = henka_ui_wrap_text(context, node->speaker, layout->width,
            layout->speaker, sizeof(layout->speaker), &layout->speaker_lines);
        if (result != HENKA_SUCCESS) return result;
    }
    result = henka_ui_wrap_text(context, node->text, layout->width,
        layout->body, sizeof(layout->body), &layout->body_lines);
    if (result != HENKA_SUCCESS) return result;
    if (!henka_checked_size_add(layout->speaker_lines, layout->body_lines, &layout->row_count) ||
        !henka_checked_size_add(layout->row_count,layout->summary_rows,&layout->row_count) ||
        !henka_checked_size_add(layout->row_count, layout->choice_count, &layout->row_count))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (requested >= layout->row_count) requested = 0U;
    /* Greedy pages preserve authored order at every measured viewport width.
     * Scan row heights without allocating a second authoritative choice list.
     * Every row must fit some page; reject before rendering a partial dialogue. */
    for (row = 0U; row < layout->row_count; ++row)
    {
        float height;
        bool choice;
        result = henka_ui_dialogue_row(context, layout, node, row, text, &height, &choice);
        if (result != HENKA_SUCCESS) return result;
        if (height > layout->content_height) return HENKA_ERROR_LIMIT;
        if (row > current_start && used + gap + height > layout->content_height)
        {
            if (!found && requested < row)
            {
                layout->page_start = current_start;
                layout->page_end = row;
                layout->previous_start = previous;
                layout->page_number = pages;
                layout->page_content_height = used;
                found = true;
            }
            previous = current_start;
            current_start = row;
            used = 0.0f;
            ++pages;
        }
        used += (row == current_start ? 0.0f : gap) + height;
    }
    if (!found)
    {
        layout->page_start = current_start;
        layout->page_end = layout->row_count;
        layout->previous_start = previous;
        layout->page_number = pages;
        layout->page_content_height = used;
    }
    layout->page_count = pages;
    return HENKA_SUCCESS;
}

static void henka_ui_dialogue_control_id(
    const henka_ui_dialogue* widget, const char* control,
    henka_dialogue_id choice_id, char out[HENKA_UI_MAX_ID_BYTES + 1U])
{
    (void)snprintf(out, HENKA_UI_MAX_ID_BYTES + 1U,
        "dialogue:%llu:%llu:%s:%llu",
        (unsigned long long)widget->scope_epoch, (unsigned long long)widget->revision,
        control, (unsigned long long)choice_id);
}

static henka_result henka_ui_dialogue_button(
    henka_ui_context* context, const char* id, henka_ui_rect bounds,
    const char* label, bool multiline, bool primary, bool* out_clicked)
{
    const size_t previous = context->draw_quad_count;
    /* Same shared pointer, focus, and keyboard authority; dialogue controls
     * retain a readable idle boundary in either existing palette. */
    *out_clicked = henka_ui_button_internal(context,id,bounds,multiline ? "" : label,
        primary ? g_ui_primary_fill : g_ui_button_fill,
        primary ? g_ui_primary_hover : g_ui_button_hover,
        primary ? g_ui_primary_active : g_ui_button_active,
        primary ? g_ui_heading_color : g_ui_muted_text_color,
        g_ui_heading_color,false,true);
    /* The existing button bool conflates no click and failed drawing.
     * A successful button always paints its backing quad. Do not commit a
     * dialogue action from a frame that could not draw a complete control. */
    if (context->draw_quad_count <= previous) return HENKA_ERROR_INVALID_STATE;
    if (multiline)
    {
        int width;
        int height;
        henka_result result = henka_ui_measure_text_for_context(context, label, 1.0f, &width, &height);
        if (result != HENKA_SUCCESS) return result;
        return henka_ui_label(context, bounds.x + HENKA_UI_BUTTON_TEXT_HORIZONTAL_PADDING,
            bounds.y + (bounds.height - (float)height) * 0.5f, 1.0f, label);
    }
    return HENKA_SUCCESS;
}

/* Game presentation is composed entirely from the active context's shared
 * palette and normal draw stream. It does not change global/editor themes. */
static henka_result henka_ui_dialogue_frame(
    henka_ui_context* context, henka_ui_rect panel,
    const henka_ui_dialogue_layout* layout)
{
    const float padding=12.0f;
    const henka_ui_rect header={panel.x,panel.y,panel.width,layout->header_advance};
    const char* title="Dialogue";
    char page[96];
    int title_width=0,title_height=0,page_width=0,page_height=0;
    henka_result result=henka_ui_measure_text_for_context(context,title,1.0f,&title_width,&title_height);
    (void)snprintf(page,sizeof(page),"Page %zu / %zu",layout->page_number,layout->page_count);
    if(result==HENKA_SUCCESS) result=henka_ui_measure_text_for_context(context,page,1.0f,&page_width,&page_height);
    if(result==HENKA_SUCCESS && (float)title_width+(float)page_width+3.0f*padding>panel.width)
    {
        (void)snprintf(page,sizeof(page),"%zu / %zu",layout->page_number,layout->page_count);
        result=henka_ui_measure_text_for_context(context,page,1.0f,&page_width,&page_height);
    }
    if(result==HENKA_SUCCESS && ((float)title_width+(float)page_width+3.0f*padding>panel.width ||
        (float)title_height+4.0f>header.height || (float)page_height+4.0f>header.height))
        result=HENKA_ERROR_LIMIT;
    if(result==HENKA_SUCCESS) result=henka_ui_push_rect(context,panel,g_ui_panel_fill);
    if(result==HENKA_SUCCESS) result=henka_ui_push_rect(context,header,g_ui_panel_header_fill);
    if(result==HENKA_SUCCESS) result=henka_ui_push_border(context,panel,1.0f,g_ui_panel_border);
    if(result==HENKA_SUCCESS) result=henka_ui_push_rect(context,
        (henka_ui_rect){panel.x,panel.y,panel.width,2.0f},g_ui_semantic_accent);
    if(result==HENKA_SUCCESS) result=henka_ui_push_rect(context,
        (henka_ui_rect){header.x,header.y+header.height-1.0f,header.width,1.0f},g_ui_panel_separator);
    if(result==HENKA_SUCCESS) result=henka_ui_draw_text(context,header.x+padding,
        header.y+(header.height-(float)title_height)*0.5f,1.0f,title,g_ui_heading_color);
    if(result==HENKA_SUCCESS) result=henka_ui_draw_text(context,header.x+header.width-padding-(float)page_width,
        header.y+(header.height-(float)page_height)*0.5f,1.0f,page,g_ui_text_color);
    return result;
}

/* One per-node index projection, not a second graph or authority. Compare
 * exact ordered indices even when the number of available choices is equal.
 * Any predicate error denies all choices but preserves the Cancel control. */
static henka_result henka_ui_dialogue_choices(henka_ui_dialogue* widget,henka_dialogue* dialogue,
    const henka_dialogue_view* view,bool* changed)
{
    *changed=false;
    if(!henka_dialogue_has_choice_gate(dialogue)) return HENKA_SUCCESS;
    const size_t count=view->node->choice_count;
    if(count>SIZE_MAX/sizeof(*widget->eligible_indices)) return HENKA_ERROR_LIMIT;
    if(count>widget->eligible_capacity)
    {
        size_t* next=henka_realloc(widget->eligible_indices,count*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        widget->eligible_indices=next;widget->eligible_capacity=count;
    }
    size_t used=0U;
    const bool prior=widget->eligible_snapshot_valid;
    *changed=!prior || widget->eligible_error;
    for(size_t i=0U;i<count;++i)
    {
        bool visible=false;
        const henka_result result=henka_dialogue_choice_available_at(dialogue,view->revision,i,&visible);
        if(result!=HENKA_SUCCESS)
        {
            return result;
        }
        if(visible)
        {
            if(!prior || used>=widget->eligible_count || widget->eligible_indices[used]!=i) *changed=true;
            widget->eligible_indices[used++]=i;
        }
    }
    if(used!=widget->eligible_count) *changed=true;
    widget->eligible_count=used;widget->eligible_snapshot_valid=true;widget->eligible_error=false;
    return HENKA_SUCCESS;
}

henka_result henka_ui_dialogue_draw_with_summary(
    henka_ui_context* context,
    henka_ui_dialogue* widget,
    henka_dialogue* dialogue,
    henka_ui_rect bounds,const henka_ui_dialogue_summary* summary,
    bool cancel_pressed,
    henka_dialogue_event* out_event)
{
    const float padding = 12.0f;
    const float gap = 4.0f;
    henka_dialogue_view view;
    henka_ui_dialogue_layout layout;
    henka_ui_draw_checkpoint checkpoint;
    bool scope_changed;
    bool layout_changed;
    bool choices_changed=false;
    bool old_press;
    bool old_release;
    bool old_enter;
    bool old_wrap;
    bool old_enrollment;
    bool clicked;
    bool cancel = false;
    size_t next_start = SIZE_MAX;
    henka_dialogue_id chosen = 0U;
    size_t row;
    float y;
    float footer_y;
    float footer_width;
    henka_ui_rect panel;
    char id[HENKA_UI_MAX_ID_BYTES + 1U];
    char text[HENKA_UI_TEXT_MAX_BYTES + 1U];
    henka_result result;

    if (out_event == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_event = (henka_dialogue_event){0};
    if (context == NULL || widget == NULL || dialogue == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_dialogue_get_view(dialogue, &view);
    if (result != HENKA_SUCCESS) return result;
    if (view.state != HENKA_DIALOGUE_ACTIVE)
    {
        if (widget->active) henka_ui_dialogue_reset(widget, context);
        return HENKA_SUCCESS;
    }
    /* Modal capture is independent of rendering success and pointer position.
     * Discard earlier navigation enrollment before any fallible layout:
     * a failed widget cannot restore or navigate hidden background controls. */
    context->wants_mouse = true;
    context->navigation_id_count = 0U;
    henka_ui_set_navigation_enrollment(context, false);
    scope_changed = !widget->active || widget->owner != dialogue || widget->revision != view.revision;
    if (scope_changed)
    {
        if (widget->scope_epoch == UINT64_MAX) return HENKA_ERROR_LIMIT;
        henka_ui_dialogue_reset(widget, context);
        ++widget->scope_epoch;
        widget->owner = dialogue;
        widget->revision = view.revision;
        widget->active = true;
    }
    /* Explicit host Escape is always available, even on an unrenderable page. */
    if (cancel_pressed)
    {
        result = henka_dialogue_cancel(dialogue, view.revision, out_event);
        if (result == HENKA_SUCCESS) henka_ui_dialogue_reset(widget, context);
        return result;
    }
    if (!context->frame_active || !context->visible) return HENKA_ERROR_INVALID_STATE;
    const bool summary_denied=summary && !summary->available;
    const bool filtered=henka_dialogue_has_choice_gate(dialogue);
    const henka_result availability=summary_denied?HENKA_SUCCESS:
        henka_ui_dialogue_choices(widget,dialogue,&view,&choices_changed);
    if(summary_denied)widget->eligible_snapshot_valid=false;
    if(availability!=HENKA_SUCCESS)
    {
        choices_changed=!widget->eligible_snapshot_valid || !widget->eligible_error || widget->eligible_count!=0U;
        widget->eligible_count=0U;widget->eligible_snapshot_valid=true;widget->eligible_error=true;
    }
    const bool summary_changed=widget->summary_owner!=(summary?summary->owner:NULL) ||
        widget->summary_revision!=(summary?summary->revision:0U) ||
        widget->summary_available!=(summary && summary->available);
    if(choices_changed || summary_changed) widget->first_item=0U;
    result = henka_ui_dialogue_prepare(context, view.node, bounds, widget->first_item,
        filtered?widget->eligible_indices:NULL,summary_denied?0U:
            filtered?widget->eligible_count:view.node->choice_count,summary,&layout);
    if (result != HENKA_SUCCESS)
    {
        widget->layout_ready = false;
        henka_ui_reset_navigation_focus(context);
        henka_ui_clear_active_id(context);
        return result;
    }
    layout_changed = choices_changed || summary_changed || !widget->layout_ready ||
        widget->layout_bounds.x != bounds.x || widget->layout_bounds.y != bounds.y ||
        widget->layout_bounds.width != bounds.width || widget->layout_bounds.height != bounds.height ||
        widget->layout_font_profile != context->font_profile ||
        widget->layout_output_scale != context->output_scale ||
        widget->layout_app_scale != context->font_app_scale_percent ||
        widget->first_item != layout.page_start;
    if (layout_changed && !scope_changed)
    {
        if (widget->scope_epoch == UINT64_MAX) return HENKA_ERROR_LIMIT;
        ++widget->scope_epoch;
    }

    henka_ui_capture_checkpoint(context, &checkpoint);
    old_press = context->mouse_left_pressed;
    old_release = context->mouse_left_released;
    old_enter = context->navigation_enter_pressed;
    old_wrap = context->navigation_wrap;
    old_enrollment = context->navigation_enrollment_enabled;
    if (scope_changed || layout_changed)
    {
        /* A new authoritative node or reflowed page must not consume a
         * previous frame's press/release or Enter activation. */
        henka_ui_reset_navigation_focus(context);
        henka_ui_clear_active_id(context);
        context->mouse_left_pressed = false;
        context->mouse_left_released = false;
        context->navigation_enter_pressed = false;
    }
    henka_ui_set_navigation_enrollment(context, true);
    henka_ui_set_navigation_wrap(context, true);
    /* The caller supplies a maximum safe envelope, not an obligation to
     * cover it. The exact measured page height keeps footer and choices in
     * the same geometry, anchored to the lower edge on every page. */
    panel = bounds;
    panel.height = fminf(bounds.height, layout.header_advance + 2.0f * gap +
        layout.page_content_height + layout.button_height + padding);
    panel.y = bounds.y + bounds.height - panel.height;
    result = henka_ui_dialogue_frame(context,panel,&layout);
    if (result != HENKA_SUCCESS) goto failed;

    y = panel.y + layout.header_advance + gap;
    for (row = layout.page_start; row < layout.page_end; ++row)
    {
        float height;
        bool choice;
        result = henka_ui_dialogue_row(context, &layout, view.node, row, text, &height, &choice);
        if (result != HENKA_SUCCESS) goto failed;
        if (choice)
        {
            size_t choice_index=row-layout.speaker_lines-layout.body_lines-layout.summary_rows;
            if(layout.choice_indices)choice_index=layout.choice_indices[choice_index];
            const henka_dialogue_choice* c=&view.node->choices[choice_index];
            const henka_ui_rect button = {bounds.x + padding, y, layout.width, height};
            henka_ui_dialogue_control_id(widget, "choice", c->id, id);
            result = henka_ui_dialogue_button(context, id, button, text, true, false, &clicked);
            if (result != HENKA_SUCCESS) goto failed;
            if (clicked && chosen == 0U) chosen = c->id;
        }
        else
        {
            const size_t body_rows=layout.speaker_lines+layout.body_lines;
            const bool summary_emphasis=row>=body_rows && layout.summary &&
                (row==body_rows || (layout.summary->available && layout.summary->rows[row-body_rows-1U].emphasis));
            const henka_vec4 color=summary_emphasis || row<layout.speaker_lines
                ? (context->theme==HENKA_UI_THEME_DARK ? g_ui_semantic_info : g_ui_heading_color)
                : g_ui_text_color;
            bool aligned=false;
            /* A receipt is easier to scan when amounts share one trailing
             * edge. Keep the existing wrapped inline layout whenever the
             * measured label and amount cannot fit as separate single lines. */
            if(layout.summary && layout.summary->available && row>body_rows &&
                row<body_rows+layout.summary_rows && !strchr(text,'\n'))
            {
                const henka_ui_dialogue_summary_row* item=&layout.summary->rows[row-body_rows-1U];
                char value[HENKA_UI_TEXT_MAX_BYTES+1U];
                int label_width=0,label_height=0,value_width=0,value_height=0;
                result=henka_ui_dialogue_summary_value(layout.summary,item,value,sizeof(value));
                if(result!=HENKA_SUCCESS)goto failed;
                if(!strpbrk(item->label,"\r\n") && !strpbrk(value,"\r\n"))
                {
                    result=henka_ui_measure_text_for_context(context,item->label,1.0f,&label_width,&label_height);
                    if(result==HENKA_SUCCESS)result=henka_ui_measure_text_for_context(context,value,1.0f,&value_width,&value_height);
                    if(result!=HENKA_SUCCESS)goto failed;
                    if((float)label_width+(float)value_width+2.0f*padding<=layout.width &&
                       (float)label_height<=height && (float)value_height<=height)
                    {
                        result=henka_ui_draw_text(context,bounds.x+padding,y,1.0f,item->label,color);
                        if(result==HENKA_SUCCESS)result=henka_ui_draw_text(context,
                            bounds.x+padding+layout.width-(float)value_width,y,1.0f,value,color);
                        if(result!=HENKA_SUCCESS)goto failed;
                        aligned=true;
                    }
                }
            }
            if(!aligned)result=henka_ui_draw_text(context,bounds.x+padding,y,1.0f,text,color);
            if (result != HENKA_SUCCESS) goto failed;
        }
        y += height + gap;
    }
    footer_width = (layout.width - 2.0f * gap) / 3.0f;
    footer_y = panel.y + panel.height - padding - layout.button_height;
    if (layout.previous_start != SIZE_MAX)
    {
        henka_ui_dialogue_control_id(widget, "back", 0U, id);
        result = henka_ui_dialogue_button(context, id,
            (henka_ui_rect){bounds.x + padding, footer_y, footer_width, layout.button_height},
            "Back", false, false, &clicked);
        if (result != HENKA_SUCCESS) goto failed;
        if (clicked) next_start = layout.previous_start;
    }
    if (layout.page_end < layout.row_count)
    {
        henka_ui_dialogue_control_id(widget, "more", 0U, id);
        result = henka_ui_dialogue_button(context, id,
            (henka_ui_rect){bounds.x + padding + footer_width + gap, footer_y, footer_width, layout.button_height},
            "More", false, true, &clicked);
        if (result != HENKA_SUCCESS) goto failed;
        if (clicked) next_start = layout.page_end;
    }
    henka_ui_dialogue_control_id(widget, "cancel", 0U, id);
    result = henka_ui_dialogue_button(context, id,
        (henka_ui_rect){bounds.x + padding + 2.0f * (footer_width + gap), footer_y, footer_width, layout.button_height},
        "Cancel", false, false, &cancel);
    if (result != HENKA_SUCCESS) goto failed;

    context->mouse_left_pressed = old_press;
    context->mouse_left_released = old_release;
    context->navigation_enter_pressed = old_enter;
    widget->first_item = layout.page_start;
    widget->layout_bounds = bounds;
    widget->layout_font_profile = context->font_profile;
    widget->layout_output_scale = context->output_scale;
    widget->layout_app_scale = context->font_app_scale_percent;
    widget->layout_ready = true;
    widget->summary_owner=summary?summary->owner:NULL;
    widget->summary_revision=summary?summary->revision:0U;
    widget->summary_available=summary && summary->available;
    henka_ui_set_navigation_enrollment(context, false);
    /* Explicit cancellation wins over any simultaneously signaled choice.
     * Only one authoritative runtime transition can be published. */
    if (cancel)
        result = henka_dialogue_cancel(dialogue, view.revision, out_event);
    else if (chosen != 0U)
        result = henka_dialogue_choose(dialogue, view.revision, chosen, out_event);
    else if (next_start != SIZE_MAX)
    {
        if (widget->scope_epoch == UINT64_MAX) return HENKA_ERROR_LIMIT;
        ++widget->scope_epoch;
        widget->first_item = next_start;
        henka_ui_reset_navigation_focus(context);
        henka_ui_clear_active_id(context);
    }
    if (out_event->kind != HENKA_DIALOGUE_EVENT_NONE)
    {
        /* The next frame must enroll the fresh revision, never stale IDs. */
        henka_ui_dialogue_reset(widget, context);
        context->navigation_id_count = 0U;
    }
    /* A failed predicate paints only the body and Cancel, reporting the
     * fault without releasing modal capture or accepting another choice. */
    return result==HENKA_SUCCESS && out_event->kind==HENKA_DIALOGUE_EVENT_NONE ? availability : result;

failed:
    henka_ui_restore_checkpoint(context, &checkpoint);
    context->mouse_left_pressed = old_press;
    context->mouse_left_released = old_release;
    context->navigation_enter_pressed = old_enter;
    context->navigation_wrap = old_wrap;
    context->navigation_enrollment_enabled = old_enrollment;
    widget->layout_ready = false;
    henka_ui_reset_navigation_focus(context);
    henka_ui_clear_active_id(context);
    return result;
}
henka_result henka_ui_dialogue_draw(henka_ui_context* context,henka_ui_dialogue* widget,
    henka_dialogue* dialogue,henka_ui_rect bounds,bool cancel_pressed,henka_dialogue_event* out_event)
{
    return henka_ui_dialogue_draw_with_summary(context,widget,dialogue,bounds,NULL,cancel_pressed,out_event);
}
