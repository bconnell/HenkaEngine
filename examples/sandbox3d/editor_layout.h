#ifndef SANDBOX3D_EDITOR_LAYOUT_H
#define SANDBOX3D_EDITOR_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/result.h>
#include <henka/ui.h>
#include <henka/workspace.h>

#include "workspace_tools.h"

typedef enum sandbox3d_editor_layout_breakpoint
{
    SANDBOX3D_EDITOR_LAYOUT_NARROW = 0,
    SANDBOX3D_EDITOR_LAYOUT_MEDIUM,
    SANDBOX3D_EDITOR_LAYOUT_WIDE,
    SANDBOX3D_EDITOR_LAYOUT_BREAKPOINT_COUNT
} sandbox3d_editor_layout_breakpoint;

typedef struct sandbox3d_editor_layout_metrics
{
    sandbox3d_editor_layout_breakpoint breakpoint;
    float outer_margin;
    float panel_gap;
    float minimum_hit_target;
    float toolbar_height;
    float sidebar_width;
    float utility_width;
    bool stack_sidebars;
} sandbox3d_editor_layout_metrics;

/* Frame-level layout is editor presentation state, not application state.
 * The builder consumes the workspace model plus explicit visibility inputs so
 * main.c does not own panel geometry and docking composition. */
typedef struct sandbox3d_editor_layout_visibility
{
    bool docked_content_visible;
    bool scene_objects_panel_visible;
    bool object_details_panel_visible;
    bool tools_panel_visible;
    bool utility_panel_visible;
    bool debug_strip_visible;
} sandbox3d_editor_layout_visibility;

typedef struct sandbox3d_editor_scene_view_header_layout
{
    henka_ui_rect context_selector;
    henka_ui_rect context_buttons[3];
    size_t context_button_count;
    henka_ui_rect tools_button;
    henka_ui_rect focus_button;
    henka_ui_rect shading_buttons[4];
    size_t shading_button_count;
    float height;
    bool context_uses_buttons;
    bool compact;
    bool narrow;
} sandbox3d_editor_scene_view_header_layout;

typedef struct sandbox3d_editor_frame_layout
{
    float outer_margin;
    float panel_gap;
    henka_ui_rect left_dock;
    henka_ui_rect scene_frame;
    sandbox3d_editor_scene_view_header_layout scene_header;
    henka_ui_rect right_dock;
    henka_ui_rect controls_panel;
    henka_ui_rect scene_objects_panel;
    henka_ui_rect object_details_panel;
    henka_ui_rect utility_panel;
    henka_viewport scene_viewport;
    henka_ui_rect debug_strip;
    henka_ui_rect left_splitter;
    henka_ui_rect right_splitter;
    sandbox3d_workspace_topology_layout left_topology;
    sandbox3d_workspace_topology_layout right_topology;
} sandbox3d_editor_frame_layout;

typedef struct sandbox3d_editor_controls_status_layout
{
    henka_ui_rect scroll_viewport;
    henka_ui_rect footer_save_settings;
    henka_ui_rect footer_reset_layout;
    henka_ui_rect footer_reset_settings;
    henka_ui_rect footer_open_legend;
} sandbox3d_editor_controls_status_layout;

typedef struct sandbox3d_editor_scene_objects_layout
{
    henka_ui_rect search_label;
    henka_ui_rect search_field;
    henka_ui_rect search_clear;
    henka_ui_rect scene_name_label;
    henka_ui_rect scene_name_field;
    henka_ui_rect scene_name_apply;
    henka_ui_rect actions_viewport;
    henka_ui_rect hierarchy_viewport;
    henka_ui_rect page_footer;
} sandbox3d_editor_scene_objects_layout;

typedef struct sandbox3d_editor_details_group_header_layout
{
    henka_ui_rect disclosure;
    henka_ui_rect up;
    henka_ui_rect down;
    float required_height;
} sandbox3d_editor_details_group_header_layout;

/* Full-size measured labels, with a second row only when the disclosure
 * and its enabled actions cannot fit together. */
henka_result sandbox3d_editor_layout_details_group_header_for_context(
    const henka_ui_context* ui, henka_ui_rect bounds, const char* label,
    bool can_up, bool can_down,
    sandbox3d_editor_details_group_header_layout* out_layout);

typedef struct sandbox3d_editor_scene_pager_layout
{
    henka_ui_rect previous;
    henka_ui_rect next;
    henka_ui_rect counter;
    float required_height;
    char counter_text[64];
} sandbox3d_editor_scene_pager_layout;

/* Measure the full-size counter and button labels against the available
 * footer width. The maximum count stabilizes the footer as pages change. */
henka_result sandbox3d_editor_layout_scene_pager_for_context(
    const henka_ui_context* ui,
    henka_ui_rect bounds,
    int maximum_count,
    int page,
    int page_count,
    sandbox3d_editor_scene_pager_layout* out_layout);

/* Convert a content-space Scene View rectangle to framebuffer pixels for the
 * renderer and scene-picking path. The output is bounded to the real drawable
 * size to absorb content-size rounding at fractional display scales. */
henka_result sandbox3d_editor_layout_content_viewport_to_framebuffer(
    henka_viewport content_viewport,
    uint16_t app_scale_percent,
    uint32_t display_scale_numerator,
    uint32_t display_scale_denominator,
    int framebuffer_width,
    int framebuffer_height,
    henka_viewport* out_framebuffer_viewport);

/* Convert physical window-content dimensions to the editor's logical layout
 * space. App scale is intentionally separate from OS display scale. */
henka_result sandbox3d_editor_layout_content_size_for_app_scale(
    int content_width,
    int content_height,
    uint16_t app_scale_percent,
    int* out_logical_width,
    int* out_logical_height);

typedef struct sandbox3d_modeling_toolbar_layout
{
    henka_ui_rect bounds;
    henka_ui_rect selection_mode;
    henka_ui_rect options_toggle;
    henka_ui_rect orientation_label;
    henka_ui_rect orientation;
    henka_ui_rect pivot_label;
    henka_ui_rect pivot;
    henka_ui_rect tool_buttons[6];
    henka_ui_rect state_summary;
    size_t tool_count;
    size_t tool_columns;
    size_t tool_rows;
    bool compact;
    bool options_expanded;
    bool options_only; /* short viewport: Options replaces the primary tool grid */
    bool options_unavailable; /* neither expanded presentation fits; collapsed stays usable */
    bool authoring_available;
} sandbox3d_modeling_toolbar_layout;

extern const char* const sandbox3d_modeling_toolbar_tool_labels[6];
extern const char* const sandbox3d_modeling_toolbar_orientation_labels[3];
extern const char* const sandbox3d_modeling_toolbar_pivot_labels[3];

/*
 * Return the responsive policy for a positive framebuffer width. Invalid
 * widths fail closed to the narrowest policy; callers that need diagnostics
 * should use sandbox3d_editor_layout_metrics_for_framebuffer().
 */
sandbox3d_editor_layout_breakpoint sandbox3d_editor_layout_breakpoint_for_width(
    int framebuffer_width);

henka_result sandbox3d_editor_layout_metrics_for_framebuffer(
    int framebuffer_width,
    int framebuffer_height,
    sandbox3d_editor_layout_metrics* out_metrics);

henka_result sandbox3d_editor_frame_layout_build(
    const henka_ui_context* ui_context,
    const sandbox3d_workspace_model* workspace,
    const sandbox3d_editor_layout_visibility* visibility,
    int framebuffer_width,
    int framebuffer_height,
    sandbox3d_editor_frame_layout* out_layout);

/* Layout the actual Scene View header controls with the active text metrics.
 * The returned bounds are shared by drawing, hit testing, and workspace
 * viewport reservation. */
henka_result sandbox3d_editor_layout_scene_view_header_for_context(
    const henka_ui_context* ui_context,
    henka_ui_rect bounds,
    sandbox3d_editor_scene_view_header_layout* out_layout);

bool sandbox3d_editor_frame_layout_is_valid(
    const sandbox3d_editor_frame_layout* layout);

/* Keep Camera/Status page content in a scrollable viewport above its fixed
 * footer actions. This prevents long page content from overlapping the
 * Settings/Reset controls in compact dock heights. */
henka_result sandbox3d_editor_layout_controls_status_page(
    henka_ui_rect panel_bounds,
    sandbox3d_editor_controls_status_layout* out_layout);

/* Split Scene Objects content into independently usable scene-name, action,
 * hierarchy, and footer regions. The action area may scroll, while the
 * hierarchy retains its own row paging and fixed page footer. Text widths and
 * heights come from the active UI font authority. A zero action-content
 * height uses a font-scaled first-frame estimate. */
henka_result sandbox3d_editor_layout_scene_objects_regions(
    henka_ui_rect panel_bounds,
    float measured_line_height,
    float measured_scene_name_label_width,
    float measured_rename_label_width,
    float desired_actions_content_height,
    float measured_footer_height,
    sandbox3d_editor_scene_objects_layout* out_layout);

/* Return the editor-owned modeling toolbar bounds for the current scene
 * frame. The navigation overlay consumes the same bounds so it cannot cover
 * the toolbar or its hit targets. */
henka_ui_rect sandbox3d_editor_layout_modeling_toolbar_bounds(
    const henka_ui_context* ui_context,
    henka_ui_rect scene_frame,
    uint16_t app_scale_percent,
    bool authoring_available,
    bool options_expanded);

henka_result sandbox3d_editor_layout_modeling_toolbar_compute(
    const henka_ui_context* ui_context,
    henka_ui_rect scene_frame,
    uint16_t app_scale_percent,
    bool authoring_available,
    bool options_expanded,
    sandbox3d_modeling_toolbar_layout* out_layout);

/* True only for visible interactive toolbar controls. Empty space and
 * informational summary text remain available for viewport interaction. */
bool sandbox3d_editor_layout_modeling_toolbar_contains_interactive_point(
    const sandbox3d_modeling_toolbar_layout* layout,
    henka_vec2 point);

/* Return the scene viewport region reserved for navigation overlays. This is
 * editor presentation geometry; it does not change the renderer viewport. */
/* The renderer maintains a valid full-size backing viewport under a
 * maximized dock, but that backing is not an interactive Scene View.
 * Hidden editor chrome still permits the dedicated fullscreen scene. */
bool sandbox3d_editor_frame_layout_scene_input_available(
    const sandbox3d_editor_frame_layout* layout, bool editor_visible);

henka_viewport sandbox3d_editor_frame_layout_navigation_viewport(
    const henka_ui_context* ui_context,
    const sandbox3d_editor_frame_layout* layout,
    bool authoring_available,
    bool options_expanded,
    uint16_t app_scale_percent);

henka_ui_rect sandbox3d_editor_frame_layout_panel_rect(
    const sandbox3d_editor_frame_layout* layout,
    sandbox3d_workspace_panel_id panel_id);

henka_ui_rect* sandbox3d_editor_frame_layout_panel_rect_slot(
    sandbox3d_editor_frame_layout* layout,
    sandbox3d_workspace_panel_id panel_id);

/*
 * Place a bounded row of equal-width controls without allocating. The output
 * array is caller-owned and is written only after all dimensions validate.
 */
henka_result sandbox3d_editor_layout_tool_row(
    henka_ui_rect bounds,
    size_t item_count,
    float minimum_item_width,
    float gap,
    henka_ui_rect* out_items,
    size_t item_capacity,
    size_t* out_item_count);

/* Place measured labels using the active UI context's text authority. Each
 * output is caller-owned; an unfit row leaves output geometry unchanged. */
henka_result sandbox3d_editor_layout_text_control_row_for_context(
    const henka_ui_context* ui_context,
    henka_ui_rect bounds,
    const char* const* labels,
    size_t item_count,
    float scale,
    float minimum_item_width,
    float horizontal_padding,
    float gap,
    henka_ui_rect* out_items,
    size_t item_capacity,
    size_t* out_item_count);

/* Pack measured controls into as few full-size rows as fit. The output is
 * published only when every item has a valid, contained hit rectangle. */
/* Scene Objects uses a shared two-column action grid, with longer measured
 * labels spanning the full width on their own row. */
henka_result sandbox3d_editor_layout_scene_action_grid_for_context(
    const henka_ui_context* ui_context,
    henka_ui_rect bounds,
    const char* const* labels,
    size_t item_count,
    henka_ui_rect* out_items,
    size_t item_capacity,
    size_t* out_row_count);

/* Equal-width primitive icon tiles. The available viewport height limits
 * one tile, not the total scrollable content. Output is transactional. */
henka_result sandbox3d_editor_layout_scene_primitive_palette(
    const henka_ui_context* ui_context, henka_ui_rect viewport,
    const char* const* labels, size_t count, henka_ui_rect* out_tiles,
    size_t tile_capacity, float* out_content_height);

henka_result sandbox3d_editor_layout_text_control_grid_for_context(
    const henka_ui_context* ui_context,
    henka_ui_rect bounds,
    const char* const* labels,
    size_t item_count,
    float scale,
    float minimum_item_width,
    float horizontal_padding,
    float horizontal_gap,
    float row_height,
    float row_gap,
    henka_ui_rect* out_items,
    size_t item_capacity,
    size_t* out_row_count);

/* Reserve every wrapped control row in the active UI flow, even while some
 * rows are outside the viewport. The produced hit rectangles include both
 * the grid gap and the flow's row spacing. A valid offscreen grid succeeds
 * with out_all_visible=false so scrolling cannot collapse its content extent. */
bool sandbox3d_editor_layout_flow_text_control_grid_for_context(
    henka_ui_context* ui_context,
    henka_ui_rect viewport,
    float flow_row_spacing,
    const char* const* labels,
    size_t item_count,
    float scale,
    float minimum_item_width,
    float horizontal_padding,
    float horizontal_gap,
    float row_height,
    float row_gap,
    henka_ui_rect* out_items,
    size_t item_capacity,
    size_t* out_row_count,
    bool* out_all_visible);

/* Layout ordinary buttons with the same canonical horizontal inset as the
 * shared UI button renderer. Callers cannot supply a competing text inset. */
bool sandbox3d_editor_layout_flow_button_grid_for_context(
    henka_ui_context* ui_context,
    henka_ui_rect viewport,
    float flow_row_spacing,
    const char* const* labels,
    size_t item_count,
    float scale,
    float minimum_item_width,
    float horizontal_gap,
    float row_height,
    float row_gap,
    henka_ui_rect* out_items,
    size_t item_capacity,
    size_t* out_row_count,
    bool* out_all_visible);

#define SANDBOX3D_EDITOR_UTILITY_TAB_COUNT 10U

/* Canonical product labels and measured geometry for Utility destinations. */
const char* sandbox3d_editor_utility_tab_label(size_t index);
henka_result sandbox3d_editor_layout_utility_tabs_for_context(
    const henka_ui_context* ui_context,
    henka_ui_rect panel_bounds,
    float app_ui_scale,
    henka_ui_rect* out_tab_rects,
    size_t tab_rect_capacity,
    size_t* out_row_count,
    float* out_row_height);

typedef struct sandbox3d_editor_details_footer_layout
{
    henka_ui_rect save_project;
    henka_ui_rect reload_project;
    float scroll_reserve;
    size_t row_count;
} sandbox3d_editor_details_footer_layout;

#define SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS 3U

typedef enum sandbox3d_editor_scene_action
{
    SANDBOX3D_EDITOR_SCENE_ACTION_NEW = 0,
    SANDBOX3D_EDITOR_SCENE_ACTION_OPEN,
    SANDBOX3D_EDITOR_SCENE_ACTION_SAVE,
    SANDBOX3D_EDITOR_SCENE_ACTION_SAVE_AS,
    SANDBOX3D_EDITOR_SCENE_ACTION_RELOAD,
    SANDBOX3D_EDITOR_SCENE_ACTION_MOVE,
    SANDBOX3D_EDITOR_SCENE_ACTION_DUPLICATE,
    SANDBOX3D_EDITOR_SCENE_ACTION_COUNT
} sandbox3d_editor_scene_action;

extern const char* const sandbox3d_editor_scene_action_labels[SANDBOX3D_EDITOR_SCENE_ACTION_COUNT];

typedef struct sandbox3d_editor_details_scene_actions_layout
{
    henka_ui_rect action_row;
    henka_ui_rect new_scene_button;
    henka_ui_rect open_scene_button;
    henka_ui_rect save_scene_button;
    henka_ui_rect save_as_button;
    henka_ui_rect reload_scene_button;
    henka_ui_rect move_scene_button;
    henka_ui_rect duplicate_scene_button;
    henka_ui_rect path_label;
    henka_ui_rect path_field;
    henka_ui_rect path_confirm_button;
    henka_ui_rect path_cancel_button;
    henka_ui_rect path_set_startup_button;
    henka_ui_rect path_delete_button;
    henka_ui_rect path_refresh_catalog_button;
    henka_ui_rect path_catalog_status_label;
    henka_ui_rect path_catalog_entry_buttons[
        SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS];
    henka_ui_rect path_catalog_previous_button;
    henka_ui_rect path_catalog_page_label;
    henka_ui_rect path_catalog_next_button;
    henka_ui_rect scroll_viewport;
    size_t path_catalog_visible_entry_count;
    bool compact;
    bool path_editor_open;
    bool path_editor_open_scene;
    bool path_editor_move_scene;
    bool path_editor_duplicate_scene;
    bool path_editor_available;
    bool visible;
} sandbox3d_editor_details_scene_actions_layout;

henka_result sandbox3d_editor_layout_details_footer_for_context(
    const henka_ui_context* ui_context,
    henka_ui_rect panel_bounds,
    sandbox3d_editor_details_footer_layout* out_layout);
henka_result sandbox3d_editor_layout_details_scene_actions(
    const henka_ui_context* ui_context,
    henka_ui_rect panel_bounds,
    henka_ui_rect base_scroll_viewport,
    bool controls_available,
    bool path_editor_open,
    sandbox3d_editor_details_scene_actions_layout* out_layout);
henka_result sandbox3d_editor_layout_details_open_scene_catalog(
    henka_ui_rect panel_bounds,
    henka_ui_rect base_scroll_viewport,
    bool controls_available,
    sandbox3d_editor_details_scene_actions_layout* out_layout);
henka_result sandbox3d_editor_layout_details_move_scene_catalog(
    henka_ui_rect panel_bounds,
    henka_ui_rect base_scroll_viewport,
    bool controls_available,
    sandbox3d_editor_details_scene_actions_layout* out_layout);
henka_result sandbox3d_editor_layout_details_duplicate_scene_catalog(
    henka_ui_rect panel_bounds,
    henka_ui_rect base_scroll_viewport,
    bool controls_available,
    sandbox3d_editor_details_scene_actions_layout* out_layout);
float sandbox3d_editor_layout_details_empty_selection_text_y(
    henka_ui_rect panel_bounds,
    const sandbox3d_editor_details_scene_actions_layout* scene_actions_layout);

#ifdef HENKA_SANDBOX3D_TEST_SEAM
/* Regression-only coverage for the retired fixed-column display helpers.
 * Product layout must use editor_text_layout's active font metrics. */
henka_result sandbox3d_editor_layout_measure_wrapped_text(
    const char* text,
    size_t max_columns,
    size_t* out_line_count);

henka_result sandbox3d_editor_layout_wrap_text(
    const char* text,
    size_t max_columns,
    char* out_text,
    size_t out_capacity,
    size_t* out_line_count);

/* Bound already-wrapped display text to a visible line and column budget.
 * The final visible line becomes a width-bounded ellipsis when lines are omitted. */
henka_result sandbox3d_editor_layout_limit_wrapped_text(
    const char* wrapped_text,
    size_t maximum_line_count,
    size_t maximum_columns,
    char* out_text,
    size_t out_capacity,
    size_t* out_line_count,
    bool* out_truncated);

/* Keep a hidden Scene Objects row on one line while preserving both the
 * object's display name and a textual state marker. Long names are bounded
 * within the name portion; the canonical scene name is never modified. */
henka_result sandbox3d_editor_layout_format_hidden_row_label(
    const char* object_name,
    size_t maximum_columns,
    char* out_text,
    size_t out_capacity,
    bool* out_name_truncated);
#endif /* HENKA_SANDBOX3D_TEST_SEAM */

/* Row heights and pages share the same text metrics so wrapped rows cannot
 * overlap the next row or the panel footer. */
henka_result sandbox3d_editor_layout_text_row_height(
    size_t line_count,
    float line_height,
    float vertical_padding,
    float minimum_height,
    float* out_height);

henka_result sandbox3d_editor_layout_clamp_row_height(
    float natural_row_height,
    float available_height,
    float minimum_row_height,
    float* out_visible_height);

henka_result sandbox3d_editor_layout_page_variable_rows(
    const size_t* row_line_counts,
    size_t row_count,
    float available_height,
    float line_height,
    float vertical_padding,
    float minimum_row_height,
    size_t requested_page,
    size_t* out_page_index,
    size_t* out_page_count,
    size_t* out_first_row,
    size_t* out_visible_row_count);

#endif
