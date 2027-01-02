#include "editor_utility_settings_layout.h"
#include "editor_scale_control.h"

#include <math.h>
#include <float.h>
#include <string.h>

static henka_ui_rect sandbox3d_utility_settings_rect(
    float x,
    float y,
    float width,
    float height)
{
    return (henka_ui_rect){x, y, width, height};
}

static bool sandbox3d_utility_settings_rect_values_are_valid(
    henka_ui_rect rect)
{
    return isfinite(rect.x) && isfinite(rect.y) &&
        isfinite(rect.width) && isfinite(rect.height) &&
        rect.width > 0.0f && rect.height > 0.0f &&
        isfinite(rect.x + rect.width) &&
        isfinite(rect.y + rect.height);
}

static bool sandbox3d_utility_settings_layout_geometry_is_valid(
    const sandbox3d_utility_settings_layout* layout)
{
    size_t index;

    if (layout == NULL ||
        !sandbox3d_utility_settings_rect_values_are_valid(layout->viewport) ||
        !sandbox3d_utility_settings_rect_values_are_valid(layout->scale_bounds) ||
        !sandbox3d_utility_settings_rect_values_are_valid(layout->weather_heading) ||
        !sandbox3d_utility_settings_rect_values_are_valid(layout->compass_heading) ||
        !isfinite(layout->content_height) || layout->content_height <= 0.0f)
    {
        return false;
    }
    for (index = 0U; index < SANDBOX3D_UTILITY_SETTINGS_ROW_COUNT; ++index)
    {
        if (!sandbox3d_utility_settings_rect_values_are_valid(layout->rows[index]))
        {
            return false;
        }
    }
    for (index = 0U; index < SANDBOX3D_UTILITY_SETTINGS_CONTROL_COUNT; ++index)
    {
        if (!sandbox3d_utility_settings_rect_values_are_valid(layout->controls[index]))
        {
            return false;
        }
    }
    return true;
}

static bool sandbox3d_utility_settings_layout_values_are_valid(
    henka_ui_rect viewport,
    float scroll_offset)
{
    return isfinite(viewport.x) && isfinite(viewport.y) &&
        isfinite(viewport.width) && isfinite(viewport.height) &&
        isfinite(scroll_offset) && viewport.width >= 112.0f &&
        viewport.height > 0.0f && scroll_offset >= 0.0f;
}

static henka_result layout_build(
    henka_ui_rect viewport,
    bool scale_stacked,
    bool weather_precision_open,bool track_toggle,bool track_open,
    float scroll_offset,
    sandbox3d_utility_settings_layout* out_layout)
{
    const float left = viewport.x;
    const float content_y = viewport.y - scroll_offset;
    const float scale_advance = scale_stacked ? 56.0f : 12.0f;
    const float exposure_stack_advance = viewport.width < 184.0f ? 30.0f : 0.0f;
    const float rows_y = content_y + scale_advance;
    float adjustment_y;
    float environment_y;
    float compass_y;
    float weather_y;
    float weather_row_height;
    float right;
    float bottom;
    float content_height;
    unsigned int adjustment_rows;
    unsigned int environment_rows;

    if (out_layout == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    memset(out_layout, 0, sizeof(*out_layout));
    if (!sandbox3d_utility_settings_layout_values_are_valid(
            viewport,
            scroll_offset))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    right = viewport.x + viewport.width;
    bottom = content_y + viewport.height;
    if (!isfinite(right) || !isfinite(bottom) ||
        right > FLT_MAX || right < -FLT_MAX ||
        bottom > FLT_MAX || bottom < -FLT_MAX)
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }

    adjustment_rows = viewport.width >= 274.0f ?
        1U : viewport.width >= 128.0f ? 2U : 4U;
    environment_rows = viewport.width >= 328.0f ?
        1U : viewport.width >= 232.0f ? 2U : 3U;
    adjustment_y = rows_y + 290.0f + exposure_stack_advance;
    environment_y = rows_y + 320.0f + exposure_stack_advance +
        (float)(adjustment_rows - 1U) * 30.0f;
    weather_y=environment_y + (float)environment_rows*30.0f+10.0f;
    weather_row_height=viewport.width>=252.0f?30.0f:(viewport.width>=160.0f?50.0f:78.0f);
    const float precision_row_height=viewport.width>=240.0f?30.0f:50.0f;
    const float precision_extra=weather_precision_open?
        precision_row_height*(float)SANDBOX3D_WEATHER_PRECISION_FIELDS+56.0f:0.0f;
    compass_y=weather_y+22.0f+5.0f*weather_row_height+84.0f+precision_extra+10.0f+(track_toggle?28.0f:0.0f)+(track_open?448.0f:0.0f);
    content_height = scale_advance +
        (compass_y - rows_y) + 186.0f + 12.0f;
    if (!isfinite(content_height) || content_height <= 0.0f ||
        content_height > FLT_MAX)
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }

    out_layout->viewport = viewport;
    out_layout->scale_bounds = sandbox3d_utility_settings_rect(
        left,
        content_y,
        viewport.width,
        scale_stacked ||
                viewport.width < SANDBOX3D_EDITOR_SCALE_COMPACT_INLINE_MIN_WIDTH
            ? 44.0f
            : 24.0f);
    out_layout->scale_stacked = scale_stacked;
    out_layout->adjustment_row_count = adjustment_rows;
    out_layout->environment_row_count = environment_rows;
    out_layout->exposure_stacked = exposure_stack_advance > 0.0f;
    out_layout->content_height = content_height;
    out_layout->weather_heading=sandbox3d_utility_settings_rect(left,weather_y,viewport.width,20.0f);
    out_layout->compass_heading = sandbox3d_utility_settings_rect(
        left,
        compass_y,
        viewport.width,
        20.0f);

    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_LAYOUT] =
        sandbox3d_utility_settings_rect(left, rows_y + 18.0f, viewport.width, 22.0f);
    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_SELECTED] =
        sandbox3d_utility_settings_rect(left, rows_y + 44.0f, viewport.width, 22.0f);
    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_GRID] =
        sandbox3d_utility_settings_rect(left, rows_y + 70.0f, viewport.width, 22.0f);
    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_SHADING] =
        sandbox3d_utility_settings_rect(left, rows_y + 96.0f, viewport.width, 22.0f);
    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_ENVIRONMENT] =
        sandbox3d_utility_settings_rect(left, rows_y + 122.0f, viewport.width, 22.0f);
    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_SKY_TIME] =
        sandbox3d_utility_settings_rect(left, rows_y + 148.0f, viewport.width, 22.0f);
    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_EXPOSURE] =
        sandbox3d_utility_settings_rect(left, rows_y + 174.0f, viewport.width, 22.0f);
    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_SENSITIVITY_SPEED] =
        sandbox3d_utility_settings_rect(
            left,
            rows_y + 234.0f + exposure_stack_advance,
            viewport.width,
            22.0f);
    out_layout->rows[SANDBOX3D_UTILITY_SETTINGS_ROW_CONTROLS] =
        sandbox3d_utility_settings_rect(
            left,
            rows_y + 260.0f + exposure_stack_advance,
            viewport.width,
            22.0f);

    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_LESS] =
        sandbox3d_utility_settings_rect(left, rows_y + 204.0f, 88.0f, 24.0f);
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_MORE] =
        sandbox3d_utility_settings_rect(
            left + (exposure_stack_advance > 0.0f ? 0.0f : 96.0f),
            rows_y + 204.0f + exposure_stack_advance,
            88.0f,
            24.0f);

    if (adjustment_rows == 1U)
    {
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_LESS] =
            sandbox3d_utility_settings_rect(left, adjustment_y, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_MORE] =
            sandbox3d_utility_settings_rect(left + 68.0f, adjustment_y, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_LESS] =
            sandbox3d_utility_settings_rect(left + 146.0f, adjustment_y, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_MORE] =
            sandbox3d_utility_settings_rect(left + 214.0f, adjustment_y, 60.0f, 24.0f);
    }
    else if (adjustment_rows == 2U)
    {
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_LESS] =
            sandbox3d_utility_settings_rect(left, adjustment_y, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_MORE] =
            sandbox3d_utility_settings_rect(left + 68.0f, adjustment_y, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_LESS] =
            sandbox3d_utility_settings_rect(left, adjustment_y + 30.0f, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_MORE] =
            sandbox3d_utility_settings_rect(left + 68.0f, adjustment_y + 30.0f, 60.0f, 24.0f);
    }
    else
    {
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_LESS] =
            sandbox3d_utility_settings_rect(left, adjustment_y, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_MORE] =
            sandbox3d_utility_settings_rect(left, adjustment_y + 30.0f, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_LESS] =
            sandbox3d_utility_settings_rect(left, adjustment_y + 60.0f, 60.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_MORE] =
            sandbox3d_utility_settings_rect(left, adjustment_y + 90.0f, 60.0f, 24.0f);
    }

    if (environment_rows == 1U)
    {
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_CYCLE] =
            sandbox3d_utility_settings_rect(left, environment_y, 112.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_TIME] =
            sandbox3d_utility_settings_rect(left + 120.0f, environment_y, 112.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_PRESET] =
            sandbox3d_utility_settings_rect(left + 240.0f, environment_y, 88.0f, 24.0f);
    }
    else if (environment_rows == 2U)
    {
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_CYCLE] =
            sandbox3d_utility_settings_rect(left, environment_y, 112.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_TIME] =
            sandbox3d_utility_settings_rect(left + 120.0f, environment_y, 112.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_PRESET] =
            sandbox3d_utility_settings_rect(left, environment_y + 30.0f, 88.0f, 24.0f);
    }
    else
    {
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_CYCLE] =
            sandbox3d_utility_settings_rect(left, environment_y, 112.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_TIME] =
            sandbox3d_utility_settings_rect(left, environment_y + 30.0f, 112.0f, 24.0f);
        out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_PRESET] =
            sandbox3d_utility_settings_rect(left, environment_y + 60.0f, 88.0f, 24.0f);
    }

    /* Weather fields share the established logical settings scroll layout.
     * Wide docks fit readout and two controls together; compact docks stack
     * without shrinking text or making a half-control unselectable. */
    for(size_t field=0U;field<5U;++field)
    {
        const float y=weather_y+22.0f+(float)field*weather_row_height;
        const size_t row=(size_t)SANDBOX3D_UTILITY_SETTINGS_ROW_WEATHER_RAIN+field;
        const size_t less=(size_t)SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_RAIN_LESS+2U*field;
        if(viewport.width>=252.0f)
        {
            const float readout_width=viewport.width-140.0f;
            out_layout->rows[row]=sandbox3d_utility_settings_rect(left,y,readout_width,22.0f);
            out_layout->controls[less]=sandbox3d_utility_settings_rect(left+readout_width+4.0f,y,64.0f,24.0f);
            out_layout->controls[less+1U]=sandbox3d_utility_settings_rect(left+readout_width+72.0f,y,64.0f,24.0f);
        }
        else if(viewport.width>=160.0f)
        {
            const float width=(viewport.width-6.0f)*0.5f;
            out_layout->rows[row]=sandbox3d_utility_settings_rect(left,y,viewport.width,22.0f);
            out_layout->controls[less]=sandbox3d_utility_settings_rect(left,y+22.0f,width,24.0f);
            out_layout->controls[less+1U]=sandbox3d_utility_settings_rect(left+width+6.0f,y+22.0f,width,24.0f);
        }
        else
        {
            out_layout->rows[row]=sandbox3d_utility_settings_rect(left,y,viewport.width,22.0f);
            out_layout->controls[less]=sandbox3d_utility_settings_rect(left,y+22.0f,viewport.width,24.0f);
            out_layout->controls[less+1U]=sandbox3d_utility_settings_rect(left,y+50.0f,viewport.width,24.0f);
        }
    }
    const float reset_y=weather_y+22.0f+5.0f*weather_row_height;
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_RESET_PHASE]=
        sandbox3d_utility_settings_rect(left,reset_y,viewport.width,24.0f);
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_CLEAR]=
        sandbox3d_utility_settings_rect(left,reset_y+28.0f,viewport.width,24.0f);
    out_layout->weather_precision_toggle=sandbox3d_utility_settings_rect(
        left,reset_y+56.0f,viewport.width,24.0f);
    out_layout->weather_precision_open=weather_precision_open;
    if(weather_precision_open)
    {
        const float top=reset_y+84.0f;
        for(size_t i=0;i<SANDBOX3D_WEATHER_PRECISION_FIELDS;++i)
        {
            const float y=top+(float)i*precision_row_height;
            const bool inline_field=viewport.width>=240.0f;
            const float label_width=inline_field?viewport.width*.48f:viewport.width;
            out_layout->weather_precision_labels[i]=sandbox3d_utility_settings_rect(
                left,y,label_width,22.0f);
            out_layout->weather_precision_fields[i]=sandbox3d_utility_settings_rect(
                inline_field?left+label_width+4.0f:left,inline_field?y:y+22.0f,
                /* Intentional 4 px right inset keeps the computed float
                 * right edge strictly within the double visibility check. */
                inline_field?viewport.width-label_width-8.0f:viewport.width,24.0f);
        }
        const float actions_y=top+precision_row_height*(float)SANDBOX3D_WEATHER_PRECISION_FIELDS;
        out_layout->weather_precision_apply=sandbox3d_utility_settings_rect(left,actions_y,viewport.width,24.0f);
        out_layout->weather_precision_cancel=sandbox3d_utility_settings_rect(left,actions_y+28.0f,viewport.width,24.0f);
    }

    const float track_y=reset_y+84.0f+precision_extra+4.0f;
    if(track_toggle) out_layout->weather_track_toggle=sandbox3d_utility_settings_rect(left,track_y,viewport.width,24.0f);
    if(track_open)
        for(size_t i=0U;i<16U;++i)
            out_layout->weather_track_rows[i]=sandbox3d_utility_settings_rect(
                left,track_y+28.0f*(float)(i+1U),viewport.width,24.0f);
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_VISIBLE] =
        sandbox3d_utility_settings_rect(left, compass_y + 22.0f, viewport.width, 24.0f);
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SIDE] =
        sandbox3d_utility_settings_rect(left, compass_y + 50.0f, viewport.width, 24.0f);
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SCALE] =
        sandbox3d_utility_settings_rect(left, compass_y + 78.0f, viewport.width, 24.0f);
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_INFO_VISIBLE] =
        sandbox3d_utility_settings_rect(left, compass_y + 106.0f, viewport.width, 24.0f);
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_INFO_MODE] =
        sandbox3d_utility_settings_rect(left, compass_y + 134.0f, viewport.width, 24.0f);
    out_layout->controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SMOOTH] =
        sandbox3d_utility_settings_rect(left, compass_y + 162.0f, viewport.width, 24.0f);

    if (!sandbox3d_utility_settings_layout_geometry_is_valid(out_layout))
    {
        memset(out_layout, 0, sizeof(*out_layout));
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    return HENKA_SUCCESS;
}

bool sandbox3d_utility_settings_rect_is_fully_visible(
    henka_ui_rect viewport,
    henka_ui_rect rect)
{
    const double viewport_right = (double)viewport.x + (double)viewport.width;
    const double viewport_bottom = (double)viewport.y + (double)viewport.height;
    const double rect_right = (double)rect.x + (double)rect.width;
    const double rect_bottom = (double)rect.y + (double)rect.height;

    return isfinite(viewport.x) && isfinite(viewport.y) &&
        isfinite(viewport.width) && isfinite(viewport.height) &&
        isfinite(rect.x) && isfinite(rect.y) &&
        isfinite(rect.width) && isfinite(rect.height) &&
        viewport.width > 0.0f && viewport.height > 0.0f &&
        rect.width > 0.0f && rect.height > 0.0f &&
        rect.x >= viewport.x && rect.y >= viewport.y &&
        rect_right <= viewport_right && rect_bottom <= viewport_bottom;
}

/* Map the two horizontal edges independently to avoid a rounding gap at
 * the right edge of the control group. Vertical geometry is unchanged. */
henka_ui_rect sandbox3d_utility_scroll_control_rect(
    henka_ui_rect viewport, float group_width, henka_ui_rect rect)
{
    float left;
    float right;
    float scale;
    if (!sandbox3d_utility_settings_rect_values_are_valid(viewport) ||
        !sandbox3d_utility_settings_rect_values_are_valid(rect) ||
        !isfinite(group_width) || group_width <= 0.0f)
    {
        return (henka_ui_rect){0};
    }
    if (viewport.width >= group_width)
    {
        return rect;
    }
    scale = viewport.width / group_width;
    left = viewport.x + (rect.x - viewport.x) * scale;
    right = viewport.x + (rect.x - viewport.x + rect.width) * scale;
    if (rect.x >= viewport.x && rect.x - viewport.x + rect.width <= group_width)
    {
        right = fminf(right, viewport.x + viewport.width);
    }
    rect.x = left;
    rect.width = right - left;
    return rect;
}

henka_result sandbox3d_utility_control_grid_build(
    const henka_ui_context* ui, henka_ui_rect viewport, float top,
    const char* const* labels, const float* total_padding, size_t count,
    henka_ui_rect* out_controls, float* out_bottom)
{
    const float gap = 6.0f;
    float row_height = 24.0f;
    float used = 0.0f;
    float row_top = top;
    size_t index;
    if (ui == NULL || !sandbox3d_utility_settings_rect_values_are_valid(viewport) ||
        !isfinite(top) || top < 0.0f || labels == NULL || total_padding == NULL ||
        count == 0U || out_controls == NULL || out_bottom == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < count; ++index)
    {
        int width = 0;
        int height = 0;
        if (!isfinite(total_padding[index]) || total_padding[index] < 0.0f ||
            labels[index] == NULL ||
            henka_ui_measure_text_for_context(ui, labels[index], 1.0f, &width, &height) != HENKA_SUCCESS ||
            width <= 0 || height <= 0)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        row_height = fmaxf(row_height, (float)height + 8.0f);
    }
    if ((double)top + (double)count * ((double)row_height + (double)gap) > FLT_MAX)
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    for (index = 0U; index < count; ++index)
    {
        int width = 0;
        int height = 0;
        float item_width;
        (void)henka_ui_measure_text_for_context(ui, labels[index], 1.0f, &width, &height);
        item_width = (float)fmin((double)viewport.width, (double)width + (double)total_padding[index]);
        if (used > 0.0f && (double)used + (double)gap + (double)item_width > viewport.width)
        {
            row_top += row_height + gap;
            used = 0.0f;
        }
        if (used > 0.0f)
        {
            used += gap;
        }
        out_controls[index] = (henka_ui_rect){viewport.x + used, row_top, item_width, row_height};
        used += item_width;
    }
    *out_bottom = row_top + row_height;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_utility_settings_layout_build(
    henka_ui_rect viewport,bool scale_stacked,bool weather_precision_open,
    float scroll_offset,sandbox3d_utility_settings_layout* out_layout)
{
    return layout_build(viewport,scale_stacked,weather_precision_open,false,false,scroll_offset,out_layout);
}
henka_result sandbox3d_utility_settings_layout_build_with_track(
    henka_ui_rect viewport,bool scale_stacked,bool weather_precision_open,
    bool track_open,float scroll_offset,sandbox3d_utility_settings_layout* out_layout)
{
    return layout_build(viewport,scale_stacked,weather_precision_open,true,track_open,scroll_offset,out_layout);
}
