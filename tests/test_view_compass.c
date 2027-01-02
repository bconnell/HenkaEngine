#include "test_suite.h"

#include <math.h>
#include <string.h>

#include <henka/camera.h>
#include <henka/persistence.h>
#include <henka/ui.h>

#include "../engine/src/ui/ui_internal.h"
#include "../examples/sandbox3d/editor_preferences.h"
#include "../examples/sandbox3d/view_compass.h"

static void henka_test_view_compass_preferences(void)
{
    henka_settings* settings = NULL;
    sandbox3d_view_compass_preferences preferences;
    sandbox3d_view_compass_preferences candidate;

    sandbox3d_view_compass_preferences_defaults(&preferences);
    HENKA_TEST_ASSERT(preferences.visible);
    HENKA_TEST_ASSERT(preferences.side == SANDBOX3D_VIEW_COMPASS_SIDE_RIGHT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(preferences.scale, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_view_compass_preferences_validate(&preferences));
    HENKA_TEST_ASSERT(sandbox3d_view_compass_scale_index(0.85f) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_view_compass_scale_index(1.15f) == 2U);

    HENKA_TEST_ASSERT(henka_settings_create(&settings) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_float(settings, "viewport.compass.scale", 2.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "viewport.compass.side", "invalid") == HENKA_SUCCESS);
    sandbox3d_view_compass_preferences_load(settings, &preferences);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(preferences.scale, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(preferences.side == SANDBOX3D_VIEW_COMPASS_SIDE_RIGHT);

    candidate = preferences;
    candidate.side = SANDBOX3D_VIEW_COMPASS_SIDE_LEFT;
    candidate.scale = 1.15f;
    HENKA_TEST_ASSERT(
        sandbox3d_view_compass_preferences_commit(
            settings,
            "build/test_tmp/view_compass.settings",
            &preferences,
            &candidate) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(preferences.side == SANDBOX3D_VIEW_COMPASS_SIDE_LEFT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_settings_get_float(settings, "viewport.compass.scale", 0.0f),
        1.15f,
        0.0001f);
    henka_settings_destroy(settings);
}

static void henka_test_view_compass_camera_math(void)
{
    const henka_vec3 target = {1.0f, 2.0f, 3.0f};
    henka_camera camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 1.5f, 0.1f, 100.0f);
    henka_camera candidate;
    henka_vec2 point;
    henka_vec2 center = {100.0f, 100.0f};
    bool front;
    float heading;
    float distance;
    size_t view;

    camera.position = (henka_vec3){7.0f, 5.0f, 9.0f};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera, target));
    HENKA_TEST_ASSERT(sandbox3d_view_compass_get_heading_degrees(&camera, &(sandbox3d_view_compass_state){0}, &heading));
    HENKA_TEST_ASSERT(isfinite(heading));
    HENKA_TEST_ASSERT(sandbox3d_view_compass_project_direction(&camera, (henka_vec3){1.0f, 0.0f, 0.0f}, 40.0f, center, &point, &front));
    HENKA_TEST_ASSERT(isfinite(point.x) && isfinite(point.y));

    distance = henka_vec3_length(henka_vec3_subtract(target, camera.position));
    for (view = 0U; view < SANDBOX3D_VIEW_COMPASS_AXIS_VIEW_COUNT; ++view)
    {
        HENKA_TEST_ASSERT(
            sandbox3d_view_compass_build_axis_camera(
                &camera,
                target,
                (sandbox3d_view_compass_axis_view)view,
                &candidate));
        HENKA_TEST_ASSERT(henka_camera_is_valid(&candidate));
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_vec3_length(henka_vec3_subtract(target, candidate.position)),
            distance,
            0.0001f);
    }

    HENKA_TEST_ASSERT(sandbox3d_view_compass_toggle_projection(&camera, target, true));
    HENKA_TEST_ASSERT(camera.projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC);
    HENKA_TEST_ASSERT(sandbox3d_view_compass_toggle_projection(&camera, target, true));
    HENKA_TEST_ASSERT(camera.projection_mode == HENKA_CAMERA_PROJECTION_PERSPECTIVE);
}

static void henka_test_view_compass_ui_capture(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    henka_ui_interaction_state interaction;

    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    henka_ui_set_visible(ui, true);
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    frame.mouse_position = (henka_vec2){50.0f, 50.0f};

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_custom_interaction(ui, "compass_globe", true, true, &interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(interaction.hovered && !interaction.pressed && !interaction.active);
    HENKA_TEST_ASSERT(henka_ui_get_wants_mouse(ui));
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame.mouse_left_down = true;
    frame.mouse_left_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_custom_interaction(ui, "compass_globe", true, true, &interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(interaction.pressed && interaction.held && interaction.active);
    HENKA_TEST_ASSERT(henka_ui_custom_interaction(ui, "compass_projection", true, true, &(henka_ui_interaction_state){0}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame.mouse_left_pressed = false;
    frame.mouse_position = (henka_vec2){500.0f, 400.0f};
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_custom_interaction(ui, "compass_globe", false, true, &interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(interaction.held && interaction.active);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame.mouse_left_down = false;
    frame.mouse_left_released = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_custom_interaction(ui, "compass_globe", false, true, &interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(interaction.released && !interaction.held);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(ui);
}

static bool henka_test_compass_same_rect(henka_ui_rect left, henka_ui_rect right)
{
    return fabsf(left.x - right.x) < 0.001f && fabsf(left.y - right.y) < 0.001f &&
        fabsf(left.width - right.width) < 0.001f && fabsf(left.height - right.height) < 0.001f;
}

static void henka_test_view_compass_projection_paint_order(void)
{
    const henka_viewport viewport = {0, 0, 640, 480};
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    sandbox3d_view_compass_preferences preferences;
    sandbox3d_view_compass_layout layout;
    sandbox3d_view_compass_state state = {0};
    henka_camera camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 1.5f, 0.1f, 100.0f);
    henka_vec3 target = {0.0f, 0.0f, 0.0f};
    bool target_valid = true;
    unsigned int pass;

    sandbox3d_view_compass_preferences_defaults(&preferences);
    camera.position = (henka_vec3){7.0f, 5.0f, 9.0f};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera, target));
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    if (ui == NULL) return;
    henka_ui_set_visible(ui, true);
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    HENKA_TEST_ASSERT(sandbox3d_view_compass_compute_layout(viewport, &preferences, &layout));
    for (pass = 0U; pass < 3U; ++pass)
    {
        size_t i;
        size_t background = SIZE_MAX;
        size_t projection = SIZE_MAX;
        preferences.show_info = pass != 2U;
        frame.mouse_position = pass == 0U ? (henka_vec2){0.0f, 0.0f} :
            (henka_vec2){layout.projection_bounds.x + 5.0f, layout.projection_bounds.y + 5.0f};
        HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
        (void)sandbox3d_view_compass_draw(ui, viewport, &camera, &target, &target_valid,
            &state, &preferences, false, 0.0);
        for (i = 0U; i < ui->draw_quad_count; ++i)
        {
            const henka_ui_draw_quad* quad = &ui->draw_quads[i];
            if (quad->kind == HENKA_UI_DRAW_QUAD_SOLID)
            {
                if (henka_test_compass_same_rect(quad->bounds, layout.info_bounds)) background = i;
                if (henka_test_compass_same_rect(quad->bounds, layout.projection_bounds)) projection = i;
            }
        }
        HENKA_TEST_ASSERT(projection != SIZE_MAX);
        if (preferences.show_info)
        {
            HENKA_TEST_ASSERT(background != SIZE_MAX);
            /* The label and its hover background must be painted above the
             * translucent info backing, not hidden underneath it. */
            HENKA_TEST_ASSERT(background < projection);
        }
        else HENKA_TEST_ASSERT(background == SIZE_MAX);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    }
    henka_ui_destroy(ui);
}

static void henka_test_compass_responsive_envelope(void)
{
    /* 1280x720 at 200% with the ordinary side panels and modeling toolbar. */
    const henka_viewport viewports[] = {{20, 30, 212, 161}, {20, 30, 640, 480}};
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    sandbox3d_view_compass_preferences preferences;
    sandbox3d_view_compass_state state = {0};
    henka_vec3 target = {0.0f, 0.0f, 0.0f};
    bool target_valid = true;
    size_t viewport_index;
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    if (ui == NULL) return;
    henka_ui_set_visible(ui, true);
    frame.framebuffer_width = 1280;
    frame.framebuffer_height = 720;
    for (viewport_index = 0U; viewport_index < sizeof(viewports) / sizeof(viewports[0]); ++viewport_index)
    {
        const henka_viewport viewport = viewports[viewport_index];
        size_t side;
        for (side = 0U; side < 2U; ++side)
        {
            float previous_width = 0.0f;
            size_t size_index;
            for (size_index = 0U; size_index < 3U; ++size_index)
            {
                sandbox3d_view_compass_layout layout;
                size_t axis;
                sandbox3d_view_compass_preferences_defaults(&preferences);
                preferences.scale = sandbox3d_view_compass_scale_for_index(size_index);
                preferences.side = (sandbox3d_view_compass_side)side;
                HENKA_TEST_ASSERT(sandbox3d_view_compass_compute_layout(viewport, &preferences, &layout));
                HENKA_TEST_ASSERT(layout.circle_bounds.width > previous_width);
                previous_width = layout.circle_bounds.width;
                /* Readable navigation controls retain a minimum logical
                 * footprint when the globe responds to narrow viewports.
                 * At 200% these are at least 68x36 physical pixels. */
                HENKA_TEST_ASSERT(layout.projection_bounds.width >= 34.0f);
                HENKA_TEST_ASSERT(layout.projection_bounds.height >= 18.0f);
                HENKA_TEST_ASSERT(layout.info_bounds.width >= 96.0f);
                HENKA_TEST_ASSERT(layout.info_bounds.height >= 22.0f);
                /* Include every painted stroke and quad in the safe viewport,
                 * not just the nominal globe circle. */
                for (axis = 0U; axis < SANDBOX3D_VIEW_COMPASS_AXIS_VIEW_COUNT; ++axis)
                {
                    henka_camera camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 1.5f, 0.1f, 100.0f);
                    henka_camera candidate;
                    size_t i;
                    camera.position = (henka_vec3){7.0f, 5.0f, 9.0f};
                    HENKA_TEST_ASSERT(henka_camera_look_at(&camera, target));
                    HENKA_TEST_ASSERT(sandbox3d_view_compass_build_axis_camera(&camera, target, (sandbox3d_view_compass_axis_view)axis, &candidate));
                    camera = candidate;
                    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
                    (void)sandbox3d_view_compass_draw(ui, viewport, &camera, &target, &target_valid, &state, &preferences, false, 0.0);
                    for (i = 0U; i < ui->draw_line_count; ++i)
                    {
                        const henka_ui_draw_line* line = &ui->draw_lines[i];
                        const float stroke = line->thickness * 0.5f;
                        HENKA_TEST_ASSERT(fminf(line->start.x, line->end.x) - stroke >= (float)viewport.x);
                        HENKA_TEST_ASSERT(fmaxf(line->start.x, line->end.x) + stroke <= (float)(viewport.x + viewport.width));
                        HENKA_TEST_ASSERT(fminf(line->start.y, line->end.y) - stroke >= (float)viewport.y);
                        HENKA_TEST_ASSERT(fmaxf(line->start.y, line->end.y) + stroke <= (float)(viewport.y + viewport.height));
                    }
                    for (i = 0U; i < ui->draw_quad_count; ++i)
                    {
                        const henka_ui_rect r = ui->draw_quads[i].bounds;
                        HENKA_TEST_ASSERT(r.x >= (float)viewport.x && r.y >= (float)viewport.y);
                        HENKA_TEST_ASSERT(r.x + r.width <= (float)(viewport.x + viewport.width));
                        HENKA_TEST_ASSERT(r.y + r.height <= (float)(viewport.y + viewport.height));
                    }
                    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
                }
            }
        }
    }
    henka_ui_destroy(ui);
}

static void henka_test_compass_nonoverlapping_axis_pointer(void)
{
    const henka_viewport viewport = {20, 30, 212, 161};
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    sandbox3d_view_compass_preferences preferences;
    sandbox3d_view_compass_layout layout;
    henka_vec3 target = {0.0f, 0.0f, 0.0f};
    bool target_valid = true;
    henka_camera start = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 1.5f, 0.1f, 100.0f);
    size_t from_axis;
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    if (ui == NULL) return;
    henka_ui_set_visible(ui, true);
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    sandbox3d_view_compass_preferences_defaults(&preferences);
    preferences.smooth_navigation = false;
    HENKA_TEST_ASSERT(sandbox3d_view_compass_compute_layout(viewport, &preferences, &layout));
    start.position = (henka_vec3){7.0f, 5.0f, 9.0f};
    HENKA_TEST_ASSERT(henka_camera_look_at(&start, target));
    for (from_axis = 0U; from_axis < SANDBOX3D_VIEW_COMPASS_AXIS_VIEW_COUNT; ++from_axis)
    {
        henka_camera from;
        sandbox3d_view_compass_marker markers[SANDBOX3D_VIEW_COMPASS_AXIS_VIEW_COUNT];
        size_t to_axis;
        HENKA_TEST_ASSERT(sandbox3d_view_compass_build_axis_camera(&start, target, (sandbox3d_view_compass_axis_view)from_axis, &from));
        HENKA_TEST_ASSERT(sandbox3d_view_compass_build_axis_markers(&from, &layout, markers));
        for (to_axis = 0U; to_axis < SANDBOX3D_VIEW_COMPASS_AXIS_VIEW_COUNT; ++to_axis)
        {
            henka_camera camera = from;
            henka_camera expected;
            sandbox3d_view_compass_state state = {0};
            size_t j;
            const henka_ui_rect r = markers[to_axis].hit_bounds;
            HENKA_TEST_ASSERT(r.x >= (float)viewport.x && r.y >= (float)viewport.y);
            HENKA_TEST_ASSERT(sandbox3d_view_compass_owns_point(viewport, &from, &state, &preferences, markers[to_axis].center));
            HENKA_TEST_ASSERT(r.x + r.width <= (float)(viewport.x + viewport.width));
            HENKA_TEST_ASSERT(r.y + r.height <= (float)(viewport.y + viewport.height));
            for (j = 0U; j < SANDBOX3D_VIEW_COMPASS_AXIS_VIEW_COUNT; ++j)
            {
                if (j != to_axis)
                    HENKA_TEST_ASSERT(!henka_ui_rect_contains(markers[j].hit_bounds, markers[to_axis].center));
            }
            HENKA_TEST_ASSERT(sandbox3d_view_compass_build_axis_camera(&from, target, (sandbox3d_view_compass_axis_view)to_axis, &expected));
            frame.mouse_position = markers[to_axis].center;
            frame.mouse_left_down = true;
            frame.mouse_left_pressed = true;
            frame.mouse_left_released = false;
            HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
            (void)sandbox3d_view_compass_draw(ui, viewport, &camera, &target, &target_valid, &state, &preferences, false, 0.0);
            HENKA_TEST_ASSERT(henka_ui_get_wants_mouse(ui));
            HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(!state.drag_active);
            frame.mouse_left_down = false;
            frame.mouse_left_pressed = false;
            frame.mouse_left_released = true;
            HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
            (void)sandbox3d_view_compass_draw(ui, viewport, &camera, &target, &target_valid, &state, &preferences, false, 0.0);
            HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_dot(henka_camera_get_forward(&camera), henka_camera_get_forward(&expected)), 1.0f, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(camera.position, expected.position)), 0.0f, 0.0001f);
        }
    }
    henka_ui_destroy(ui);
}

static void henka_test_compass_prestage_pointer_ownership(void)
{
    const henka_viewport viewport = {20, 30, 212, 161};
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    sandbox3d_view_compass_preferences preferences;
    sandbox3d_view_compass_layout layout;
    sandbox3d_view_compass_state state = {0};
    henka_camera camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 1.5f, 0.1f, 100.0f);
    henka_vec3 target = {0.0f, 0.0f, 0.0f};
    bool target_valid = true;
    const henka_vec2 outside = {22.0f, 185.0f};
    henka_vec2 hit;
    sandbox3d_view_compass_preferences_defaults(&preferences);
    camera.position = (henka_vec3){7.0f, 5.0f, 9.0f};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera, target));
    HENKA_TEST_ASSERT(sandbox3d_view_compass_compute_layout(viewport, &preferences, &layout));
    HENKA_TEST_ASSERT(!sandbox3d_view_compass_owns_point(viewport, &camera, &state, &preferences, outside));
    hit = (henka_vec2){layout.projection_bounds.x + layout.projection_bounds.width * 0.5f,
        layout.projection_bounds.y + layout.projection_bounds.height * 0.5f};
    HENKA_TEST_ASSERT(sandbox3d_view_compass_owns_point(viewport, &camera, &state, &preferences, hit));
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    if (ui == NULL) return;
    henka_ui_set_visible(ui, true);
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    frame.mouse_position = hit;
    frame.mouse_left_down = true;
    frame.mouse_left_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    (void)sandbox3d_view_compass_draw(ui, viewport, &camera, &target, &target_valid, &state, &preferences, false, 0.0);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    frame.mouse_left_down = false;
    frame.mouse_left_pressed = false;
    frame.mouse_left_released = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_view_compass_draw(ui, viewport, &camera, &target, &target_valid, &state, &preferences, false, 0.0));
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(camera.projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC);
    preferences.show_info = false;
    HENKA_TEST_ASSERT(sandbox3d_view_compass_owns_point(viewport, &camera, &state, &preferences, hit));
    HENKA_TEST_ASSERT(!sandbox3d_view_compass_owns_point(viewport, &camera, &state, &preferences,
        (henka_vec2){layout.info_cycle_bounds.x + 1.0f, layout.info_cycle_bounds.y + 1.0f}));
    state.drag_active = true;
    HENKA_TEST_ASSERT(sandbox3d_view_compass_owns_point(viewport, &camera, &state, &preferences, outside));
    preferences.visible = false;
    HENKA_TEST_ASSERT(!sandbox3d_view_compass_owns_point(viewport, &camera, &state, &preferences, hit));
    henka_ui_destroy(ui);
}

static void henka_test_compass_readable_compact_position(void)
{
    const henka_viewport viewport = {20, 30, 212, 161};
    sandbox3d_view_compass_preferences preferences;
    sandbox3d_view_compass_layout layout;
    size_t size_index;
    sandbox3d_view_compass_preferences_defaults(&preferences);
    preferences.info_mode = SANDBOX3D_VIEW_COMPASS_INFO_POSITION;
    for (size_index = 0U; size_index < 3U; ++size_index)
    {
        preferences.scale = sandbox3d_view_compass_scale_for_index(size_index);
        HENKA_TEST_ASSERT(sandbox3d_view_compass_compute_layout(viewport, &preferences, &layout));
        HENKA_TEST_ASSERT(layout.info_bounds.height >= 45.0f);
        HENKA_TEST_ASSERT(layout.projection_bounds.height >= 18.0f);
        HENKA_TEST_ASSERT(layout.info_bounds.x >= (float)viewport.x);
        HENKA_TEST_ASSERT(layout.info_bounds.y + layout.info_bounds.height <= (float)(viewport.y + viewport.height));
    }
    HENKA_TEST_ASSERT(!sandbox3d_view_compass_compute_layout(
        (henka_viewport){0, 0, 80, 40}, &preferences, &layout));
    HENKA_TEST_ASSERT(preferences.visible);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(preferences.scale, 1.15f, 0.001f);
}

static void henka_test_compass_laptop_footprint(void)
{
    /* Exact scene aperture from the 1280x720 native editor visual witness. */
    const henka_viewport viewport = {302, 136, 612, 568};
    sandbox3d_view_compass_preferences preferences;
    sandbox3d_view_compass_layout layout;
    sandbox3d_view_compass_state state = {0};
    henka_camera camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 612.0f / 568.0f, 0.1f, 1000.0f);
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    henka_vec3 target = {0};
    bool target_valid = true;
    float min_x = 10000.0f, max_x = -10000.0f, min_y = 10000.0f, max_y = -10000.0f;
    sandbox3d_view_compass_preferences_defaults(&preferences);
    HENKA_TEST_ASSERT(sandbox3d_view_compass_compute_layout(viewport, &preferences, &layout));
    camera.position = (henka_vec3){0.0f, 6.0f, 12.0f};
    camera.yaw_radians = 270.0f * HENKA_DEG_TO_RAD;
    camera.pitch_radians = -26.0f * HENKA_DEG_TO_RAD;
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    henka_ui_set_visible(ui, true);
    frame.framebuffer_width = 1280;
    frame.framebuffer_height = 720;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    (void)sandbox3d_view_compass_draw(ui, viewport, &camera, &target, &target_valid, &state, &preferences, false, 0.0);
    for (size_t i = 0U; i < ui->draw_line_count; ++i)
    {
        const henka_ui_draw_line* line = &ui->draw_lines[i];
        const float half = line->thickness * .5f;
        min_x = fminf(min_x, fminf(line->start.x, line->end.x) - half);
        max_x = fmaxf(max_x, fmaxf(line->start.x, line->end.x) + half);
        min_y = fminf(min_y, fminf(line->start.y, line->end.y) - half);
        max_y = fmaxf(max_y, fmaxf(line->start.y, line->end.y) + half);
    }
    for (size_t i = 0U; i < ui->draw_quad_count; ++i)
    {
        const henka_ui_rect r = ui->draw_quads[i].bounds;
        min_x = fminf(min_x, r.x); max_x = fmaxf(max_x, r.x + r.width);
        min_y = fminf(min_y, r.y); max_y = fmaxf(max_y, r.y + r.height);
    }
    for (size_t i = 0U; i < ui->draw_triangle_count; ++i)
        for (size_t j = 0U; j < 3U; ++j)
        {
            const henka_vec2 v = ui->draw_triangles[i].points[j];
            min_x = fminf(min_x, v.x); max_x = fmaxf(max_x, v.x);
            min_y = fminf(min_y, v.y); max_y = fmaxf(max_y, v.y);
        }
    const size_t vertices = 6U * (ui->draw_line_count + ui->draw_quad_count) +
        3U * ui->draw_triangle_count;
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(ui);
    HENKA_TEST_ASSERT(max_x - min_x <= 160.0f);
    HENKA_TEST_ASSERT(max_y - min_y <= 185.0f);
    HENKA_TEST_ASSERT(vertices <= 7200U);
    HENKA_TEST_ASSERT(min_x >= viewport.x && max_x <= viewport.x + viewport.width);
    HENKA_TEST_ASSERT(min_y >= viewport.y && max_y <= viewport.y + viewport.height);

    /* Compact geometry must not tax accessibility: retain the actual
     * default marker's 26 logical-unit hit targets at this normal aperture.
     * Probe oblique and axial views, including near-pole overlap cases. */
    for (int yaw = 0; yaw < 360; yaw += 10)
        for (int pitch = -85; pitch <= 85; pitch += 5)
        {
            sandbox3d_view_compass_marker markers[SANDBOX3D_VIEW_COMPASS_AXIS_VIEW_COUNT];
            camera.yaw_radians = (float)yaw * HENKA_DEG_TO_RAD;
            camera.pitch_radians = (float)pitch * HENKA_DEG_TO_RAD;
            HENKA_TEST_ASSERT(sandbox3d_view_compass_build_axis_markers(&camera, &layout, markers));
            for (size_t i = 0U; i < SANDBOX3D_VIEW_COMPASS_AXIS_VIEW_COUNT; ++i)
            {
                const henka_ui_rect r = markers[i].hit_bounds;
                HENKA_TEST_ASSERT_FLOAT_CLOSE(r.width, 26.0f, .001f);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(r.height, 26.0f, .001f);
                for (size_t j = 0U; j < i; ++j)
                {
                    const henka_ui_rect q = markers[j].hit_bounds;
                    HENKA_TEST_ASSERT(r.x >= q.x + q.width || q.x >= r.x + r.width ||
                        r.y >= q.y + q.height || q.y >= r.y + r.height);
                }
                HENKA_TEST_ASSERT(sandbox3d_view_compass_owns_point(viewport, &camera,
                    &state, &preferences, markers[i].center));
            }
        }
}

void henka_test_view_compass(void)
{
    sandbox3d_view_compass_layout layout;
    sandbox3d_view_compass_preferences preferences;

    sandbox3d_view_compass_preferences_defaults(&preferences);
    HENKA_TEST_ASSERT(sandbox3d_view_compass_compute_layout((henka_viewport){0, 0, 640, 480}, &preferences, &layout));
    HENKA_TEST_ASSERT(layout.circle_bounds.width <= 160.0f);
    HENKA_TEST_ASSERT(layout.circle_bounds.height <= 160.0f);
    HENKA_TEST_ASSERT(layout.circle_bounds.x > 400.0f);
    preferences.side = SANDBOX3D_VIEW_COMPASS_SIDE_LEFT;
    HENKA_TEST_ASSERT(sandbox3d_view_compass_compute_layout((henka_viewport){0, 0, 640, 480}, &preferences, &layout));
    HENKA_TEST_ASSERT(layout.circle_bounds.x < 100.0f);

    henka_test_view_compass_preferences();
    henka_test_view_compass_camera_math();
    henka_test_view_compass_ui_capture();
    henka_test_view_compass_projection_paint_order();
    henka_test_compass_responsive_envelope();
    henka_test_compass_nonoverlapping_axis_pointer();
    henka_test_compass_prestage_pointer_ownership();
    henka_test_compass_readable_compact_position();
    henka_test_compass_laptop_footprint();
}
