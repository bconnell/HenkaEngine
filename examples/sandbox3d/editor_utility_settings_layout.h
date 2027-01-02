#ifndef SANDBOX3D_EDITOR_UTILITY_SETTINGS_LAYOUT_H
#define SANDBOX3D_EDITOR_UTILITY_SETTINGS_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>

#include <henka/ui.h>
#include "editor_weather_precision.h"

typedef enum sandbox3d_utility_settings_row
{
    SANDBOX3D_UTILITY_SETTINGS_ROW_LAYOUT = 0,
    SANDBOX3D_UTILITY_SETTINGS_ROW_SELECTED,
    SANDBOX3D_UTILITY_SETTINGS_ROW_GRID,
    SANDBOX3D_UTILITY_SETTINGS_ROW_SHADING,
    SANDBOX3D_UTILITY_SETTINGS_ROW_ENVIRONMENT,
    SANDBOX3D_UTILITY_SETTINGS_ROW_SKY_TIME,
    SANDBOX3D_UTILITY_SETTINGS_ROW_EXPOSURE,
    SANDBOX3D_UTILITY_SETTINGS_ROW_SENSITIVITY_SPEED,
    SANDBOX3D_UTILITY_SETTINGS_ROW_CONTROLS,
    SANDBOX3D_UTILITY_SETTINGS_ROW_WEATHER_RAIN,
    SANDBOX3D_UTILITY_SETTINGS_ROW_WEATHER_SNOW,
    SANDBOX3D_UTILITY_SETTINGS_ROW_WEATHER_STORM,
    SANDBOX3D_UTILITY_SETTINGS_ROW_WEATHER_WIND_X,
    SANDBOX3D_UTILITY_SETTINGS_ROW_WEATHER_WIND_Z,
    SANDBOX3D_UTILITY_SETTINGS_ROW_COUNT
} sandbox3d_utility_settings_row;

typedef enum sandbox3d_utility_settings_control
{
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_LESS = 0,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_MORE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_LESS,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_MORE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_LESS,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_MORE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_CYCLE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_TIME,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_PRESET,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_VISIBLE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SIDE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SCALE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_INFO_VISIBLE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_INFO_MODE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SMOOTH,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_RAIN_LESS,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_RAIN_MORE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_SNOW_LESS,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_SNOW_MORE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_STORM_LESS,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_STORM_MORE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_WIND_X_LESS,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_WIND_X_MORE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_WIND_Z_LESS,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_WIND_Z_MORE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_RESET_PHASE,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_CLEAR,
    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COUNT
} sandbox3d_utility_settings_control;

typedef struct sandbox3d_utility_settings_layout
{
    henka_ui_rect viewport;
    henka_ui_rect scale_bounds;
    henka_ui_rect rows[SANDBOX3D_UTILITY_SETTINGS_ROW_COUNT];
    henka_ui_rect controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_COUNT];
    henka_ui_rect weather_heading;
    henka_ui_rect weather_precision_toggle;
    henka_ui_rect weather_precision_labels[SANDBOX3D_WEATHER_PRECISION_FIELDS];
    henka_ui_rect weather_precision_fields[SANDBOX3D_WEATHER_PRECISION_FIELDS];
    henka_ui_rect weather_precision_apply;
    henka_ui_rect weather_precision_cancel;
    bool weather_precision_open;
    henka_ui_rect weather_track_toggle;
    henka_ui_rect weather_track_rows[16];
    henka_ui_rect compass_heading;
    float content_height;
    unsigned int adjustment_row_count;
    unsigned int environment_row_count;
    bool exposure_stacked;
    bool scale_stacked;
} sandbox3d_utility_settings_layout;

/* Builds the single geometry authority used by Utility Settings drawing,
 * scrolling, automation telemetry, and hit-target visibility checks. The
 * offset moves content only; the viewport remains fixed inside the dock. */
henka_result sandbox3d_utility_settings_layout_build(
    henka_ui_rect viewport,
    bool scale_stacked,
    bool weather_precision_open,
    float scroll_offset,
    sandbox3d_utility_settings_layout* out_layout);

henka_result sandbox3d_utility_settings_layout_build_with_track(
    henka_ui_rect viewport,bool scale_stacked,bool weather_precision_open,
    bool track_open,float scroll_offset,sandbox3d_utility_settings_layout* out_layout);

bool sandbox3d_utility_settings_rect_is_fully_visible(
    henka_ui_rect viewport,
    henka_ui_rect rect);

/* Fit an existing horizontal control group to a compact Utility viewport. */
henka_ui_rect sandbox3d_utility_scroll_control_rect(
    henka_ui_rect viewport, float group_width, henka_ui_rect rect);

/* Layout measured ordered controls in row-major order; the caller supplies
 * the complete labels and renderer-specific horizontal padding. Rectangles
 * use logical content coordinates until the caller applies its scroll offset. */
henka_result sandbox3d_utility_control_grid_build(
    const henka_ui_context* ui, henka_ui_rect viewport, float top,
    const char* const* labels, const float* total_padding, size_t count,
    henka_ui_rect* out_controls, float* out_bottom);

#endif
