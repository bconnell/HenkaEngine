#include "test_suite.h"

#include <float.h>
#include <string.h>

#include <henka/action.h>
#include <henka/core.h>
#include <henka/gizmo.h>

static void henka_test_gizmo_snap_range(void)
{
    float snapped=17.0f;
    const float step=FLT_MAX*0.6f;
    HENKA_TEST_ASSERT(henka_gizmo_snap_move(FLT_MAX,step,&snapped)==HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(snapped==17.0f);
    HENKA_TEST_ASSERT(henka_gizmo_snap_rotate(-FLT_MAX,step,&snapped)==HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(snapped==17.0f);
    HENKA_TEST_ASSERT(henka_gizmo_snap_scale(FLT_MAX,step,0.01f,&snapped)==HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(snapped==17.0f);
    HENKA_TEST_ASSERT(henka_gizmo_snap_move(FLT_MAX,FLT_MIN,&snapped)==HENKA_SUCCESS && snapped==FLT_MAX);
    HENKA_TEST_ASSERT(henka_gizmo_snap_rotate(-FLT_MAX,FLT_MIN,&snapped)==HENKA_SUCCESS && snapped==-FLT_MAX);
    HENKA_TEST_ASSERT(henka_gizmo_snap_scale(FLT_MAX,FLT_MIN,0.01f,&snapped)==HENKA_SUCCESS && snapped==FLT_MAX);
    HENKA_TEST_ASSERT(henka_gizmo_snap_move(8388609.0f,1.0f,&snapped)==HENKA_SUCCESS && snapped==8388609.0f);
    HENKA_TEST_ASSERT(henka_gizmo_snap_move(-1.5f,1.0f,&snapped)==HENKA_SUCCESS && snapped==-1.0f);
    HENKA_TEST_ASSERT(henka_gizmo_snap_move(0.25f,0.1f,&snapped)==HENKA_SUCCESS && snapped==0.3f);
}

static void henka_test_gizmo_perpendicular_drag(henka_gizmo_mode mode, henka_gizmo_axis axis)
{
    henka_gizmo_drag_state drag={0};
    drag.dragging=true;
    drag.active_mode=mode;
    drag.active_axis=axis;
    drag.drag_start_transform=henka_transform_identity();
    drag.drag_start_transform.position=(henka_vec3){0.13f,-0.37f,1.52f};
    drag.drag_start_transform.scale=(henka_vec3){-0.003f,0.117f,1.27f};
    drag.drag_start_mouse_local=(henka_vec2){50,10};
    drag.drag_center_screen=(henka_vec2){10,10};
    drag.drag_axis_screen_direction=(henka_vec2){1,0};
    drag.drag_axis_screen_length=40;
    drag.drag_start_projection=40;
    drag.gizmo_size=1;
    henka_gizmo_snap_settings snap={0};
    snap.enabled=true;
    snap.move_snap_increment=0.25f;
    snap.scale_snap_increment=0.3f;
    snap.minimum_scale=0.01f;
    henka_transform result;
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag,(henka_vec2){50,34},&snap,&result)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(result.position.x==0.13f && result.position.y==-0.37f && result.position.z==1.52f);
    HENKA_TEST_ASSERT(result.scale.x==-0.003f && result.scale.y==0.117f && result.scale.z==1.27f);
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag,(henka_vec2){70,34},&snap,&result)==HENKA_SUCCESS);
    if (mode==HENKA_GIZMO_MODE_MOVE)
    {
        HENKA_TEST_ASSERT(result.position.x!=0.13f || result.position.y!=-0.37f || result.position.z!=1.52f);
    }
    else
    {
        HENKA_TEST_ASSERT(result.scale.x<0 && (result.scale.x!=-0.003f ||
            result.scale.y!=0.117f || result.scale.z!=1.27f));
    }
}

static void henka_test_gizmo_hit_geometry(void)
{
    const henka_vec2 origin = {0.0f, 0.0f};
    const henka_vec2 short_end = {0.001f, 0.0f};
    const henka_vec2 bad_line[] = {{0,0}, {1,0}, {NAN,0}};
    float distance = 17.0f;
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_segment_2d(
        origin, origin, short_end, NAN, &distance) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_polyline_2d(
        origin, bad_line, 3U, 1.0f, &distance) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(distance == 17.0f);
    HENKA_TEST_ASSERT(!henka_gizmo_hit_test_rect_2d(origin, origin, short_end, INFINITY));
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_segment_2d(
        short_end, origin, short_end, 0.0001f, &distance) == HENKA_SUCCESS && distance == 0.0f);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_segment_2d((henka_vec2){0,2},
        (henka_vec2){-FLT_MAX,0}, (henka_vec2){FLT_MAX,0}, 2.0f, &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(distance, 2.0f, 0.000001f);
    const henka_vec2 duplicate[] = {origin, origin};
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_polyline_2d(
        (henka_vec2){FLT_MAX, 0}, duplicate, 2U, FLT_MAX, &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(distance == FLT_MAX);
}

static void henka_test_gizmo_model_limits(void)
{
    henka_gizmo_model model = {0};
    henka_gizmo_overlay_model overlay;
    henka_gizmo_handle_hit hit = {0};
    henka_gizmo_drag_state drag;
    model.valid = true;
    model.handle_count = 1U;
    model.handles[0].visible = true;
    model.handles[0].type = HENKA_GIZMO_HANDLE_ROTATE_RING;
    model.handles[0].point_count = HENKA_GIZMO_RING_SAMPLES + 1U;
    HENKA_TEST_ASSERT(henka_gizmo_build_overlay_model(&model, &overlay) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_ERROR_INVALID_ARGUMENT);
    model.handles[0].point_count = 0U;
    model.handle_count = HENKA_GIZMO_MAX_HANDLES + 1U;
    hit.hit = true;
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_build_overlay_model(&model, &overlay) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_ERROR_INVALID_ARGUMENT);
}

static void henka_test_gizmo_ray_parameters(void)
{
    const henka_vec3 origin = {0};
    const henka_vec3 normal = {0, 0, 1};
    henka_ray ray = {{0, 0, 4}, {0, 0, -2}};
    float distance = -1.0f;
    henka_vec3 point = {1, 2, 3};
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_uniform_handle(origin, ray, 0.5f, &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(distance, 2.0f, 0.00001f);
    ray.direction.z = -0.00001f;
    HENKA_TEST_ASSERT(henka_gizmo_intersect_ray_plane(ray, origin, normal, &point, &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(distance * ray.direction.z, -4.0f, 0.00001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(point.z, 0.0f, 0.00001f);
    ray.direction.z = -FLT_MIN;
    ray.origin.z = FLT_MAX;
    distance = 17.0f;
    point = normal;
    HENKA_TEST_ASSERT(henka_gizmo_intersect_ray_plane(ray, origin, normal, &point, &distance) == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_uniform_handle(origin, ray, 0.5f, &distance) == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(distance == 17.0f && point.z == 1.0f);
    ray.origin.z = 4.0f;
    ray.direction.z = NAN;
    distance = 17.0f;
    point = normal;
    HENKA_TEST_ASSERT(henka_gizmo_intersect_ray_plane(ray, origin, normal, &point, &distance) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_uniform_handle(origin, ray, 0.5f, &distance) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(distance == 17.0f && point.z == 1.0f);
    henka_gizmo_axis axis = HENKA_GIZMO_AXIS_NONE;
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_axis(origin, ray, 1.0f, 0.1f, &axis, &distance) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_rotation_rings(origin, ray, 1.0f, 0.1f, &axis, &distance) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(axis == HENKA_GIZMO_AXIS_NONE && distance == 17.0f);
    ray.direction = origin;
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_uniform_handle(ray.origin, ray, 0.5f, &distance) == HENKA_ERROR_INVALID_ARGUMENT);
    ray.direction.z = -1.0f;
    ray.origin.x = 2.0f;
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_uniform_handle(origin, ray, 0.5f, &distance) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(distance == 17.0f);
}

static void henka_test_gizmo_move_projection(void)
{
    henka_camera camera = henka_camera_create_orthographic(6.0f, 1.0f, 0.1f, 100.0f);
    camera.position = (henka_vec3){0, 0, 5};
    camera.pitch_radians = 0;
    const henka_viewport viewport = {100, 80, 600, 600};
    henka_gizmo_model model;
    henka_gizmo_handle_hit hit;
    henka_gizmo_drag_state drag;
    henka_transform result;
    HENKA_TEST_ASSERT(henka_gizmo_build_model(&camera, viewport, 1, henka_transform_identity(),
        HENKA_GIZMO_MODE_MOVE, (henka_vec2){405, 380}, 1.0f, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.axis == HENKA_GIZMO_AXIS_X);
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
        &drag, (henka_vec2){355, 300}, NULL, &result) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(result.position.x, 0.5f, 0.00001f);
    HENKA_TEST_ASSERT(result.position.z == 0.0f);
    for (size_t i = 0; i < model.handle_count; ++i)
        HENKA_TEST_ASSERT(model.handles[i].axis != HENKA_GIZMO_AXIS_Z);

    HENKA_TEST_ASSERT(model.handle_count == 4U);
}

static void henka_test_gizmo_stale_move_hit(void)
{
    henka_gizmo_model model = {0};
    henka_gizmo_handle_hit hit = {0};
    henka_gizmo_drag_state drag = {0};
    model.valid = true;
    model.mode = HENKA_GIZMO_MODE_MOVE;
    model.handle_count = 1U;
    model.handles[0].mode = model.mode;
    model.handles[0].type = HENKA_GIZMO_HANDLE_MOVE_AXIS;
    model.handles[0].axis = HENKA_GIZMO_AXIS_X;
    model.handles[0].screen_end.x = 80.0f;
    model.handles[0].visible = true;
    model.handles[0].hit_tolerance = 4.0f;
    model.mouse_local.x = 40.0f;
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS && hit.hit);
    model.mode = HENKA_GIZMO_MODE_SCALE;
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!drag.dragging);
    model.mode = HENKA_GIZMO_MODE_MOVE;
    /* A stale hit must not activate a hidden or collapsed shaft. */
    drag.dragging = false;
    model.handles[0].visible = false;
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!drag.dragging);
    model.handles[0].visible = true;
    model.handles[0].screen_end = model.handles[0].screen_start;
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!drag.dragging);
}

static void henka_test_gizmo_projection_range(void)
{
    const henka_vec3 origin = {0, 0, 0};
    const henka_vec3 axis = {1, 0, 0};
    const henka_vec3 forward = {0, 0, -1};
    henka_ray start = {{-FLT_MAX, 0, 4}, forward};
    henka_ray current = {{FLT_MAX, 0, 4}, forward};
    float delta = 17.0f;
    HENKA_TEST_ASSERT(henka_gizmo_project_axis_delta(origin, axis, forward, start, current, &delta)
        == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(delta == 17.0f);

    /* Large perpendicular motion must not contaminate the selected axis. */
    start.origin = (henka_vec3){2, -FLT_MAX, 4};
    current.origin = (henka_vec3){5, FLT_MAX, 4};
    HENKA_TEST_ASSERT(henka_gizmo_project_axis_delta(origin, axis, forward, start, current, &delta)
        == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(delta == 3.0f);
}

static void henka_test_gizmo_rotation_pivot(void)
{
    henka_gizmo_drag_state drag = {0};
    henka_transform output = henka_transform_identity();
    drag.dragging = true;
    drag.active_mode = HENKA_GIZMO_MODE_ROTATE;
    drag.active_axis = HENKA_GIZMO_AXIS_Z;
    drag.drag_start_transform = output;
    drag.drag_center_screen = (henka_vec2){50, 50};
    drag.drag_start_mouse_local = (henka_vec2){50, 70};
    drag.drag_start_angle = HENKA_PI * 0.5f;
    output.scale.x = 7.0f;
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag, drag.drag_center_screen, NULL, &output)
        == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(output.scale.x == 7.0f);
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag, (henka_vec2){70, 50}, NULL, &output)
        == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(output.rotation.w != 1.0f);
}

static void henka_test_gizmo_invalid_press(void)
{
    henka_gizmo_model model = {0};
    henka_gizmo_handle_hit hit = {0};
    henka_gizmo_drag_state drag = {0};
    model.valid = true;
    model.mode = HENKA_GIZMO_MODE_ROTATE;
    model.handle_count = 1U;
    model.handles[0].mode = model.mode;
    model.handles[0].visible = true;
    model.handles[0].type = hit.type = HENKA_GIZMO_HANDLE_ROTATE_RING;
    model.handles[0].axis = hit.axis = HENKA_GIZMO_AXIS_X;
    hit.hit = true;
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!drag.dragging);
}

static void henka_test_gizmo_invalid_restore(void)
{
    henka_gizmo_drag_state drag = {0};
    henka_transform output = henka_transform_identity();
    drag.dragging = true;
    drag.active_mode = HENKA_GIZMO_MODE_MOVE;
    drag.active_axis = HENKA_GIZMO_AXIS_X;
    drag.drag_start_transform = output;
    drag.drag_start_transform.scale.x = NAN;
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag, drag.drag_start_mouse_local, NULL, &output)
        == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(output.scale.x == 1.0f);
}

static void henka_test_gizmo_extreme_pick(bool ring, bool distant)
{
    const henka_vec3 origin = {distant ? -FLT_MAX : 0.0f, 0, 0};
    const henka_ray ray = {{distant ? FLT_MAX : 1.0f, 0, distant ? 4.0f : FLT_MAX}, {0, 0, -1}};
    henka_gizmo_axis axis = HENKA_GIZMO_AXIS_NONE;
    float distance = 17.0f;
    const henka_result result = ring
        ? henka_gizmo_hit_test_rotation_rings(origin, ray, 1.0f, 0.1f, &axis, &distance)
        : henka_gizmo_hit_test_axis(origin, ray, 2.0f, 0.1f, &axis, &distance);
    if (distant)
    {
        HENKA_TEST_ASSERT(result == HENKA_ERROR_UNKNOWN);
        HENKA_TEST_ASSERT(axis == HENKA_GIZMO_AXIS_NONE && distance == 17.0f);
    }
    else
    {
        HENKA_TEST_ASSERT(result == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(axis == (ring ? HENKA_GIZMO_AXIS_Z : HENKA_GIZMO_AXIS_X));
        HENKA_TEST_ASSERT(distance == FLT_MAX);
    }
}

static void henka_test_gizmo_large_rotation(void)
{
    const henka_vec3 pivot = {-FLT_MAX, 0, 0};
    const henka_vec3 axis = {0, 0, 1};
    const henka_ray start = {{FLT_MAX, 0, 4}, {0, 0, -1}};
    const henka_ray end = {{-FLT_MAX, 1, 4}, {0, 0, -1}};
    float angle = 0.0f;
    HENKA_TEST_ASSERT(henka_gizmo_project_rotation_delta(pivot, axis, start, end, &angle) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(angle, HENKA_PI * 0.5f, 0.00001f);
}

static void henka_test_gizmo_plane_range(bool rotate)
{
    const henka_vec3 origin = {0, 0, 0};
    const henka_vec3 axis = {1, 0, 0};
    const henka_vec3 forward = {0, 0, -1};
    const henka_ray start = {{1, 0, 4}, {0, 0, -1}};
    const henka_ray end = {{0, 1, FLT_MAX}, {0, 0, -0.5f}};
    float value = 17.0f;
    const henka_result result = rotate
        ? henka_gizmo_project_rotation_delta(origin, forward, start, end, &value)
        : henka_gizmo_project_axis_delta(origin, axis, forward, start, end, &value);
    HENKA_TEST_ASSERT(result == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(value == 17.0f);
}

static void henka_test_gizmo_direction_scale(bool rotate)
{
    const henka_vec3 origin = {0, 0, 0};
    const henka_vec3 forward = {0, 0, -1};
    const henka_ray start = {{1, 0, 4}, {0, 0, -1}};
    const henka_ray end = {{2, 2, 4}, {0, 0, -1}};
    float value = 17.0f;
    if (rotate)
    {
        const henka_vec3 axis = {0, 0, 0.0000001f};
        HENKA_TEST_ASSERT(henka_gizmo_project_rotation_delta(origin, axis, start, end, &value) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(value, HENKA_PI * 0.25f, 0.00001f);
    }
    else
    {
        const henka_vec3 axis = {0.0000001f, 0, 0};
        HENKA_TEST_ASSERT(henka_gizmo_project_axis_delta(origin, axis, forward, start, end, &value) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(value, 1.0f, 0.00001f);
    }
}

static void henka_test_gizmo_ring_selection(bool pivot)
{
    henka_camera camera = henka_camera_create_orthographic(6.0f, 1.0f, 0.1f, 100.0f);
    const henka_viewport viewport = {100, 80, 600, 600};
    henka_gizmo_model model;
    henka_gizmo_handle_hit hit;
    camera.position = (henka_vec3){0, 0, 5};
    camera.pitch_radians = 0.0f;
    HENKA_TEST_ASSERT(henka_gizmo_build_model(&camera, viewport, 1, henka_transform_identity(),
        HENKA_GIZMO_MODE_ROTATE, (henka_vec2){400, 380}, 1.0f, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.handle_count == 3U);
    model.mouse_local = model.screen_center;
    if (!pivot)
    {
        /* Between the projected axes, inside the 100 pixel ring. */
        model.mouse_local.x += 40.0f;
        model.mouse_local.y += 40.0f;
    }
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!hit.hit && hit.in_dead_zone);
    model.mouse_local = model.screen_center;
    model.mouse_local.x += 100.0f;
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.type == HENKA_GIZMO_HANDLE_ROTATE_RING);
    model.mouse_local.x += 40.0f;
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!hit.hit && !hit.in_dead_zone);
}

static void henka_test_gizmo_uniform_step(float travel, float expected)
{
    henka_gizmo_drag_state drag = {0};
    henka_gizmo_snap_settings snap = {0};
    henka_transform output;
    drag.dragging = true;
    drag.active_mode = HENKA_GIZMO_MODE_SCALE;
    drag.active_axis = HENKA_GIZMO_AXIS_UNIFORM;
    drag.drag_start_transform = henka_transform_identity();
    drag.drag_start_transform.scale = (henka_vec3){-2, 3, 4};
    drag.drag_axis_screen_direction = (henka_vec2){1, 0};
    drag.drag_start_projection = 20.0f;
    snap.enabled = true;
    snap.scale_snap_increment = 0.3f;
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
        &drag, (henka_vec2){travel, 0}, &snap, &output) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(output.scale.x, -2.0f * expected, 0.00001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(output.scale.y, 3.0f * expected, 0.00001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(output.scale.z, 4.0f * expected, 0.00001f);
}

static void henka_test_gizmo_rotation_no_step(bool snapped)
{
    henka_gizmo_drag_state drag = {0};
    henka_gizmo_snap_settings snap = {0};
    henka_transform output;
    drag.dragging = true;
    drag.active_mode = HENKA_GIZMO_MODE_ROTATE;
    drag.active_axis = HENKA_GIZMO_AXIS_Z;
    drag.drag_start_transform = henka_transform_identity();
    drag.drag_start_mouse_local = (henka_vec2){100, 0};
    snap.enabled = snapped;
    snap.rotate_snap_increment = 0.25f;
    const henka_vec2 cursor = {120, snapped ? 1.0f : 0.0f};
    for (int i = 1; i <= 256; ++i)
    {
        const henka_quat original = henka_quat_from_axis_angle((henka_vec3){1, 2, 3}, (float)i * 0.01f);
        drag.drag_start_transform.rotation = original;
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag, cursor, &snap, &output) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(output.rotation.x == original.x && output.rotation.y == original.y &&
            output.rotation.z == original.z && output.rotation.w == original.w);
    }
}

static void henka_test_gizmo_rotation_tracking(henka_gizmo_axis axis, float side, bool perspective)
{
    henka_gizmo_snap_settings snap = {0};
    snap.enabled = perspective;
    snap.rotate_snap_increment = HENKA_PI / 12.0f;
    henka_camera camera = perspective
        ? henka_camera_create_perspective(HENKA_PI / 3.0f, 1.0f, 0.1f, 100.0f)
        : henka_camera_create_orthographic(6.0f, 1.0f, 0.1f, 100.0f);
    const henka_viewport viewport = {100, 80, 600, 600};
    henka_gizmo_model model;
    henka_gizmo_handle_hit hit;
    henka_gizmo_drag_state drag;
    henka_transform output;
    henka_vec2 start, end, projected;
    henka_vec3 direction;
    const float diagonal = sqrtf(0.5f);
    const henka_vec3 point = {axis == HENKA_GIZMO_AXIS_X ? 0.0f : diagonal,
        axis == HENKA_GIZMO_AXIS_Y ? 0.0f : diagonal, axis == HENKA_GIZMO_AXIS_Z ? 0.0f : diagonal};
    HENKA_TEST_ASSERT(henka_gizmo_get_axis_direction(axis, &direction) == HENKA_SUCCESS);
    camera.roll_radians = perspective ? 0.3f : 0.0f;
    camera.position = henka_vec3_scale(direction, side * 5.0f);
    camera.pitch_radians = axis == HENKA_GIZMO_AXIS_Y ? -side * HENKA_PI * 0.5f : 0.0f;
    camera.yaw_radians = axis == HENKA_GIZMO_AXIS_X ? (side > 0 ? HENKA_PI : 0.0f) : -side * HENKA_PI * 0.5f;
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 600, 600, point, &start, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(&camera, viewport, 1, henka_transform_identity(),
        HENKA_GIZMO_MODE_ROTATE, (henka_vec2){start.x + 100, start.y + 80}, 1.0f, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS && hit.hit && hit.axis == axis);
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
    /* Follow quarter turns in both screen directions. */
    for (int sign = -1; sign <= 1; sign += 2)
    {
        end.x = model.screen_center.x - (float)sign * (start.y - model.screen_center.y);
        end.y = model.screen_center.y + (float)sign * (start.x - model.screen_center.x);
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag, end, &snap, &output) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 600, 600,
            henka_quat_rotate_vec3(output.rotation, point), &projected, NULL) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.x, end.x, 0.001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.y, end.y, 0.001f);
    }
}

static void henka_test_gizmo_oblique_rotation(bool perspective, float side, bool snap_enabled, float pitch)
{
    const henka_viewport viewport = {100, 80, 600, 600};
    henka_camera camera = perspective
        ? henka_camera_create_perspective(HENKA_PI / 3.0f, 1.0f, 0.1f, 100.0f)
        : henka_camera_create_orthographic(6.0f, 1.0f, 0.1f, 100.0f);
    henka_gizmo_snap_settings snap = {0};
    henka_gizmo_model model;
    henka_gizmo_handle_hit hit;
    henka_gizmo_drag_state drag;
    henka_transform output;
    henka_vec2 start, end, projected;
    const float d = sqrtf(0.5f);
    const henka_vec3 point = {d, d, 0};
    snap.enabled = snap_enabled;
    snap.rotate_snap_increment = HENKA_PI / 12.0f;
    camera.yaw_radians = -side * HENKA_PI / 6.0f;
    camera.pitch_radians = pitch;
    camera.roll_radians = 0.27f;
    camera.position = henka_vec3_scale(henka_camera_get_forward(&camera), -5.0f);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 600, 600, point, &start, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(&camera, viewport, 1, henka_transform_identity(),
        HENKA_GIZMO_MODE_ROTATE, (henka_vec2){start.x + 100, start.y + 80}, 1.0f, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS &&
        hit.hit && hit.axis == HENKA_GIZMO_AXIS_Z);
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
    for (int sign = -1; sign <= 1; sign += 2)
    {
        const henka_vec3 target = {-d * (float)sign, d * (float)sign, 0};
        HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 600, 600, target, &end, NULL) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag, end, &snap, &output) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 600, 600,
            henka_quat_rotate_vec3(output.rotation, point), &projected, NULL) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.x, end.x, 0.001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.y, end.y, 0.001f);
    }
}

static void henka_test_gizmo_depth_drag(bool perspective, float side, henka_gizmo_mode mode, float start_x)
{
    henka_camera camera = perspective
        ? henka_camera_create_perspective(HENKA_PI / 3.0f, 1.0f, 0.1f, 100.0f)
        : henka_camera_create_orthographic(6.0f, 1.0f, 0.1f, 100.0f);
    const henka_viewport viewport = {100, 80, 600, 600};
    henka_gizmo_model model;
    henka_gizmo_handle_hit hit;
    henka_gizmo_drag_state drag;
    henka_transform output;
    henka_vec2 start, end;
    henka_transform original = henka_transform_identity();
    original.scale.x = -2.0f;
    camera.yaw_radians = -HENKA_PI * 0.5f + side * 0.6f;
    camera.pitch_radians = 0.35f;
    camera.roll_radians = 0.2f;
    camera.position = henka_vec3_scale(henka_camera_get_forward(&camera), -4.0f);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 600, 600,
        (henka_vec3){start_x, 0, 0}, &start, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(&camera, viewport, 1, original, mode,
        (henka_vec2){start.x + 100, start.y + 80}, 1.0f, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS &&
        hit.hit && hit.axis == HENKA_GIZMO_AXIS_X);
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
    if (perspective)
    {
        /* A pointer beyond the vanishing point cannot map to a visible
         * point on this axis. Reject it without publishing a transform. */
        const float beyond = side * 2000.0f;
        const henka_vec2 invalid = {
            drag.drag_center_screen.x + beyond * drag.drag_axis_screen_direction.x,
            drag.drag_center_screen.y + beyond * drag.drag_axis_screen_direction.y};
        output = original;
        output.position.x = 17.0f;
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag, invalid, NULL, &output)
            == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(output.position.x == 17.0f && output.scale.x == original.scale.x);
    }
    for (int sign = -1; sign <= 1; sign += 2)
    {
        const float target = start_x + (float)sign * 0.4f;
        HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 600, 600,
            (henka_vec3){target, 0, 0}, &end, NULL) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&drag, end, NULL, &output) == HENKA_SUCCESS);
        if (mode == HENKA_GIZMO_MODE_MOVE)
        {
            HENKA_TEST_ASSERT_FLOAT_CLOSE(output.position.x, target - start_x, 0.00001f);
            HENKA_TEST_ASSERT(output.position.y == 0 && output.position.z == 0);
        }
        else
        {
            HENKA_TEST_ASSERT_FLOAT_CLOSE(output.scale.x, original.scale.x * target / start_x, 0.00001f);
            HENKA_TEST_ASSERT(output.scale.y == 1 && output.scale.z == 1);
        }
    }
}

void henka_test_gizmo(void)
{
    for (int side = -1; side <= 1; side += 2)
    {
        for (int perspective = 0; perspective <= 1; ++perspective)
        {
            henka_test_gizmo_depth_drag(perspective != 0, (float)side, HENKA_GIZMO_MODE_MOVE, 1.0f);
            henka_test_gizmo_depth_drag(perspective != 0, (float)side, HENKA_GIZMO_MODE_MOVE, 0.6f);
            henka_test_gizmo_depth_drag(perspective != 0, (float)side, HENKA_GIZMO_MODE_SCALE, 0.7f);
        }
    }
    for (int side = -1; side <= 1; side += 2)
    {
        for (int tilt = 0; tilt <= 1; ++tilt)
        {
            const float pitch = 0.28f * (float)tilt;
            henka_test_gizmo_oblique_rotation(false, (float)side, false, pitch);
            henka_test_gizmo_oblique_rotation(true, (float)side, false, pitch);
            henka_test_gizmo_oblique_rotation(false, (float)side, true, pitch);
            henka_test_gizmo_oblique_rotation(true, (float)side, true, pitch);
        }
    }
    for (henka_gizmo_axis axis = HENKA_GIZMO_AXIS_X; axis <= HENKA_GIZMO_AXIS_Z; ++axis)
    {
        henka_test_gizmo_rotation_tracking(axis, 1.0f, false);
        henka_test_gizmo_rotation_tracking(axis, -1.0f, false);
        henka_test_gizmo_rotation_tracking(axis, 1.0f, true);
        henka_test_gizmo_rotation_tracking(axis, -1.0f, true);
    }
    henka_test_gizmo_rotation_no_step(false);
    henka_test_gizmo_rotation_no_step(true);
    henka_test_gizmo_uniform_step(1.0f, 1.0f);
    henka_test_gizmo_uniform_step(-1.0f, 1.0f);
    henka_test_gizmo_uniform_step(6.0f, 1.3f);
    henka_test_gizmo_uniform_step(-6.0f, 0.7f);
    henka_test_gizmo_ring_selection(false);
    henka_test_gizmo_ring_selection(true);
    henka_test_gizmo_direction_scale(false);
    henka_test_gizmo_direction_scale(true);
    henka_test_gizmo_extreme_pick(false, true);
    henka_test_gizmo_extreme_pick(true, true);
    henka_test_gizmo_extreme_pick(false, false);
    henka_test_gizmo_extreme_pick(true, false);
    henka_test_gizmo_large_rotation();
    henka_test_gizmo_plane_range(false);
    henka_test_gizmo_plane_range(true);
    henka_test_gizmo_invalid_press();
    henka_test_gizmo_invalid_restore();
    henka_test_gizmo_projection_range();
    henka_test_gizmo_rotation_pivot();
    henka_gizmo_drag_state invalid_rotation = {0};
    henka_transform unchanged = henka_transform_identity();
    invalid_rotation.dragging = true;
    invalid_rotation.active_mode = HENKA_GIZMO_MODE_ROTATE;
    invalid_rotation.active_axis = HENKA_GIZMO_AXIS_Z;
    invalid_rotation.drag_start_angle = NAN;
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
        &invalid_rotation, (henka_vec2){1,1}, NULL, &unchanged) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(unchanged.scale.x == 1.0f);
    henka_test_gizmo_move_projection();
    henka_test_gizmo_stale_move_hit();
    henka_test_gizmo_ray_parameters();
    henka_test_gizmo_snap_range();
    henka_test_gizmo_hit_geometry();
    henka_test_gizmo_model_limits();
    henka_test_gizmo_perpendicular_drag(HENKA_GIZMO_MODE_MOVE,HENKA_GIZMO_AXIS_X);
    henka_test_gizmo_perpendicular_drag(HENKA_GIZMO_MODE_MOVE,HENKA_GIZMO_AXIS_Y);
    henka_test_gizmo_perpendicular_drag(HENKA_GIZMO_MODE_MOVE,HENKA_GIZMO_AXIS_Z);
    henka_test_gizmo_perpendicular_drag(HENKA_GIZMO_MODE_SCALE,HENKA_GIZMO_AXIS_X);
    henka_test_gizmo_perpendicular_drag(HENKA_GIZMO_MODE_SCALE,HENKA_GIZMO_AXIS_Y);
    henka_test_gizmo_perpendicular_drag(HENKA_GIZMO_MODE_SCALE,HENKA_GIZMO_AXIS_Z);
    henka_test_gizmo_perpendicular_drag(HENKA_GIZMO_MODE_SCALE,HENKA_GIZMO_AXIS_UNIFORM);
    henka_action_context* actions;
    henka_action_request request;
    henka_action_result action_result;
    henka_camera camera;
    henka_camera scale_camera;
    float distance;
    henka_gizmo_drag_state drag;
    henka_gizmo_handle_hit hit;
    henka_gizmo_model model;
    henka_gizmo_overlay_model overlay;
    henka_gizmo_snap_settings snap;
    henka_scene* scene;
    float snapped;
    henka_transform transform;
    henka_transform transformed;
    henka_vec3 expected_axis_direction;
    henka_vec3 actual_axis_direction;
    henka_entity cube;
    float value;
    henka_gizmo_axis axis;
    size_t handle_index;
    size_t overlay_index;
    henka_vec2 ring_points[5];
    henka_vec2 screen_point;
    henka_viewport viewport;

    {
        /* A filled move box should beat a differently colored shaft passing
         * underneath it, even if the shaft's mathematical distance is zero. */
        henka_gizmo_model overlapping={0};
        overlapping.valid=true;
        overlapping.mode=HENKA_GIZMO_MODE_MOVE;
        overlapping.handle_count=2U;
        overlapping.mouse_local=(henka_vec2){15,8};
        overlapping.handles[0].visible=true;
        overlapping.handles[0].type=HENKA_GIZMO_HANDLE_MOVE_AXIS;
        overlapping.handles[0].axis=HENKA_GIZMO_AXIS_Y;
        overlapping.handles[0].screen_start=(henka_vec2){0,8};
        overlapping.handles[0].screen_end=(henka_vec2){30,8};
        overlapping.handles[0].hit_tolerance=10;
        overlapping.handles[1].visible=true;
        overlapping.handles[1].type=HENKA_GIZMO_HANDLE_MOVE_BOX;
        overlapping.handles[1].axis=HENKA_GIZMO_AXIS_X;
        overlapping.handles[1].screen_center=(henka_vec2){14,14};
        overlapping.handles[1].screen_half_extents=(henka_vec2){6,6};
        overlapping.handles[1].hit_tolerance=4;
        HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&overlapping,&hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hit.hit && hit.axis==HENKA_GIZMO_AXIS_X && hit.type==HENKA_GIZMO_HANDLE_MOVE_BOX);
    }
    HENKA_TEST_ASSERT(henka_gizmo_get_axis_direction(HENKA_GIZMO_AXIS_X, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_snap_move(1.14f, 0.25f, &snapped) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(snapped, 1.25f, 0.0001f);
    HENKA_TEST_ASSERT(henka_gizmo_snap_rotate(20.0f * HENKA_DEG_TO_RAD, 15.0f * HENKA_DEG_TO_RAD, &snapped) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(snapped, 15.0f * HENKA_DEG_TO_RAD, 0.0001f);
    HENKA_TEST_ASSERT(henka_gizmo_snap_scale(0.02f, 0.1f, 0.05f, &snapped) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(snapped, 0.1f, 0.0001f);
    HENKA_TEST_ASSERT(henka_gizmo_snap_move(NAN, 0.25f, &snapped) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_snap_rotate(1.0f, NAN, &snapped) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_gizmo_snap_scale(1.0f, 0.0f, 0.05f, &snapped) == HENKA_ERROR_INVALID_ARGUMENT);

    memset(&drag, 0, sizeof(drag));
    drag.dragging = true;
    drag.active_mode = HENKA_GIZMO_MODE_SCALE;
    drag.active_axis = HENKA_GIZMO_AXIS_UNIFORM;
    drag.drag_start_transform = henka_transform_identity();
    drag.drag_center_screen = (henka_vec2){0.0f, 0.0f};
    drag.drag_axis_screen_direction = (henka_vec2){1.0f, 0.0f};
    drag.drag_start_projection = 10.0f;
    snap.enabled = true;
    snap.scale_snap_increment = 0.0f;
    snap.minimum_scale = 0.01f;
    transformed = henka_transform_identity();
    transformed.position.x = 123.0f;
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
        &drag,
        (henka_vec2){20.0f, 0.0f},
        &snap,
        &transformed) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.position.x, 123.0f, 0.0001f);

    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_axis(
            (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_ray){{0.5f, 0.0f, 3.0f}, {0.0f, 0.0f, -1.0f}},
            1.5f,
            0.25f,
            &axis,
            &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(axis == HENKA_GIZMO_AXIS_X);

    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_axis(
            (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_ray){{0.0f, 2.0f, 3.0f}, {0.0f, 0.0f, -1.0f}},
            1.5f,
            0.2f,
            &axis,
            &distance) != HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_rotation_rings(
            (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_ray){{1.0f, 2.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
            1.0f,
            0.2f,
            &axis,
            &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(axis == HENKA_GIZMO_AXIS_Y);

    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_uniform_handle(
            (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_ray){{0.0f, 0.0f, 3.0f}, {0.0f, 0.0f, -1.0f}},
            0.5f,
            &distance) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_gizmo_project_axis_delta(
            (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_vec3){1.0f, 0.0f, 0.0f},
            (henka_vec3){0.0f, 0.0f, -1.0f},
            (henka_ray){{1.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}},
            (henka_ray){{2.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}},
            &value) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(value, 1.0f, 0.0001f);

    HENKA_TEST_ASSERT(
        henka_gizmo_project_rotation_delta(
            (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_vec3){0.0f, 1.0f, 0.0f},
            (henka_ray){{1.0f, 2.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
            (henka_ray){{0.0f, 2.0f, 1.0f}, {0.0f, -1.0f, 0.0f}},
            &value) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(fabsf(value), 90.0f * HENKA_DEG_TO_RAD, 0.0001f);

    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_segment_2d(
            (henka_vec2){110.0f, 101.0f},
            (henka_vec2){100.0f, 100.0f},
            (henka_vec2){160.0f, 100.0f},
            8.0f,
            &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_rect_2d(
            (henka_vec2){206.0f, 206.0f},
            (henka_vec2){200.0f, 200.0f},
            (henka_vec2){10.0f, 10.0f},
            4.0f) == true);
    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_rect_2d(
            (henka_vec2){220.5f, 200.0f},
            (henka_vec2){200.0f, 200.0f},
            (henka_vec2){10.0f, 10.0f},
            4.0f) == false);

    ring_points[0] = (henka_vec2){150.0f, 100.0f};
    ring_points[1] = (henka_vec2){100.0f, 150.0f};
    ring_points[2] = (henka_vec2){50.0f, 100.0f};
    ring_points[3] = (henka_vec2){100.0f, 50.0f};
    ring_points[4] = (henka_vec2){150.0f, 100.0f};
    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_polyline_2d(
            (henka_vec2){148.0f, 102.0f},
            ring_points,
            5U,
            10.0f,
            &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_gizmo_hit_test_polyline_2d(
            (henka_vec2){100.0f, 100.0f},
            ring_points,
            5U,
            6.0f,
            &distance) != HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_action_context_create(&actions) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_action_context_set_scene(actions, scene) == HENKA_SUCCESS);
    camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 16.0f / 9.0f, 0.1f, 100.0f);
    camera.position = (henka_vec3){0.0f, 1.5f, 4.5f};
    HENKA_TEST_ASSERT(henka_action_context_set_camera(actions, &camera) == HENKA_SUCCESS);

    memset(&request, 0, sizeof(request));
    request.command = HENKA_ACTION_COMMAND_ADD_PRIMITIVE_OBJECT;
    request.params.add_primitive.primitive = HENKA_ACTION_PRIMITIVE_CUBE;
    request.params.add_primitive.name = "Gizmo Cube";
    request.params.add_primitive.transform = henka_transform_identity();
    request.params.add_primitive.transform.position = (henka_vec3){0.0f, 0.5f, 0.0f};
    request.params.add_primitive.visible = true;
    HENKA_TEST_ASSERT(henka_action_execute(actions, &request, &action_result) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(action_result.success);
    cube = action_result.affected_entity;

    memset(&request, 0, sizeof(request));
    request.command = HENKA_ACTION_COMMAND_SELECT_OBJECT;
    request.params.entity.entity = cube;
    HENKA_TEST_ASSERT(henka_action_execute(actions, &request, &action_result) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(action_result.success);

    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, cube, &transform) == HENKA_SUCCESS);
    viewport = (henka_viewport){100, 80, 960, 540};
    snap.enabled = true;
    snap.move_snap_increment = 0.25f;
    snap.rotate_snap_increment = 15.0f * HENKA_DEG_TO_RAD;
    snap.scale_snap_increment = 0.1f;
    snap.minimum_scale = 0.01f;

    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, viewport.width, viewport.height, transform.position, &screen_point, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_MOVE,
        (henka_vec2){(float)viewport.x + screen_point.x + 15.0f, (float)viewport.y + screen_point.y + 15.0f},
        1.0f,
        &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!hit.hit);
    HENKA_TEST_ASSERT(hit.in_dead_zone);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_MOVE,
        (henka_vec2){(float)viewport.x + screen_point.x + 24.0f, (float)viewport.y + screen_point.y + 24.0f},
        1.0f,
        &model) == HENKA_SUCCESS);
    for (handle_index = 0U; handle_index < model.handle_count; ++handle_index)
    {
        if (model.handles[handle_index].type == HENKA_GIZMO_HANDLE_MOVE_BOX &&
            model.handles[handle_index].axis == HENKA_GIZMO_AXIS_X)
        {
            screen_point = model.handles[handle_index].screen_center;
            break;
        }
    }
    HENKA_TEST_ASSERT(handle_index < model.handle_count);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_MOVE,
        (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
        1.0f,
        &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_MOVE,
        (henka_vec2){10.0f, 10.0f},
        1.0f,
        &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!hit.hit);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_MOVE,
        (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
        1.0f,
        &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit);
    HENKA_TEST_ASSERT(hit.axis == HENKA_GIZMO_AXIS_X);
    HENKA_TEST_ASSERT(henka_gizmo_build_overlay_model(&model, &overlay) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(overlay.valid);
    HENKA_TEST_ASSERT(overlay.target_entity == cube);
    HENKA_TEST_ASSERT(overlay.primitive_count == model.handle_count);
    overlay_index = 0U;
    while (overlay_index < overlay.primitive_count &&
        !(overlay.primitives[overlay_index].axis == HENKA_GIZMO_AXIS_X &&
            overlay.primitives[overlay_index].handle_type == HENKA_GIZMO_HANDLE_MOVE_AXIS))
    {
        overlay_index += 1U;
    }
    HENKA_TEST_ASSERT(overlay_index < overlay.primitive_count);
    HENKA_TEST_ASSERT(overlay.primitives[overlay_index].type == HENKA_GIZMO_OVERLAY_PRIMITIVE_LINE);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(overlay.primitives[overlay_index].start.x, model.handles[0].screen_start.x, 0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(overlay.primitives[overlay_index].end.y, model.handles[0].screen_end.y, 0.001f);
    overlay_index = 0U;
    while (overlay_index < overlay.primitive_count &&
        !(overlay.primitives[overlay_index].axis == HENKA_GIZMO_AXIS_X &&
            overlay.primitives[overlay_index].handle_type == HENKA_GIZMO_HANDLE_MOVE_BOX))
    {
        overlay_index += 1U;
    }
    HENKA_TEST_ASSERT(overlay_index < overlay.primitive_count);
    HENKA_TEST_ASSERT(overlay.primitives[overlay_index].type == HENKA_GIZMO_OVERLAY_PRIMITIVE_RECT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(overlay.primitives[overlay_index].center.x, model.handles[1].screen_center.x, 0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(overlay.primitives[overlay_index].half_extents.y, model.handles[1].screen_half_extents.y, 0.001f);
    {
        /* When the shaft is hidden by chrome, the visible end box must still
         * carry a valid drag projection and move its entity. */
        henka_gizmo_model box_only=model;
        henka_gizmo_handle_hit box_hit;
        henka_gizmo_drag_state box_drag;
        box_only.handles[0]=model.handles[1];
        box_only.handle_count=1U;
        box_only.mouse_local=box_only.handles[0].screen_center;
        HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&box_only,&box_hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(box_hit.hit && box_hit.type==HENKA_GIZMO_HANDLE_MOVE_BOX);
        HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&box_only,&box_hit,&box_drag)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(box_drag.drag_axis_screen_length>1.0f);
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&box_drag,(henka_vec2){
            box_drag.drag_start_mouse_local.x+box_drag.drag_axis_screen_direction.x*25.0f,
            box_drag.drag_start_mouse_local.y+box_drag.drag_axis_screen_direction.y*25.0f},
            NULL,&transformed)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(transformed.position.x!=transform.position.x);
    }
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(drag.target_entity == cube);
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
        &drag,
        (henka_vec2){
            drag.drag_start_mouse_local.x + drag.drag_axis_screen_direction.x * 80.0f,
            drag.drag_start_mouse_local.y + drag.drag_axis_screen_direction.y * 80.0f},
        &snap,
        &transformed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(transformed.position.x != transform.position.x);
    memset(&request, 0, sizeof(request));
    request.command = HENKA_ACTION_COMMAND_SET_POSITION;
    request.params.set_position.entity = cube;
    request.params.set_position.position = transformed.position;
    HENKA_TEST_ASSERT(henka_action_execute(actions, &request, &action_result) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(action_result.success);

    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, cube, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_SCALE,
        (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
        1.0f,
        &model) == HENKA_SUCCESS);
    for (handle_index = 0U; handle_index < model.handle_count; ++handle_index)
    {
        if (model.handles[handle_index].type == HENKA_GIZMO_HANDLE_SCALE_UNIFORM)
        {
            screen_point = model.handles[handle_index].screen_center;
            break;
        }
    }
    HENKA_TEST_ASSERT(handle_index < model.handle_count);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_SCALE,
        (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
        1.0f,
        &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit);
    HENKA_TEST_ASSERT(hit.axis == HENKA_GIZMO_AXIS_UNIFORM);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_rect_2d(
        model.mouse_local,
        model.handles[handle_index].screen_center,
        model.handles[handle_index].screen_half_extents,
        model.handles[handle_index].hit_tolerance));
    HENKA_TEST_ASSERT(henka_gizmo_build_overlay_model(&model, &overlay) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(overlay.primitive_count == model.handle_count);
    HENKA_TEST_ASSERT(overlay.primitives[0].type == HENKA_GIZMO_OVERLAY_PRIMITIVE_RECT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(overlay.primitives[0].center.x, model.handles[handle_index].screen_center.x, 0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(overlay.primitives[0].half_extents.y, model.handles[handle_index].screen_half_extents.y, 0.001f);
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
    /* Clicking the exact center and releasing cannot shrink the selected
     * geometry; moving a snapped uniform handle preserves all proportions. */
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
        &drag, drag.drag_start_mouse_local, &snap, &transformed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.x, transform.scale.x, 0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.y, transform.scale.y, 0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.z, transform.scale.z, 0.001f);
    {
        const henka_vec2 center = model.mouse_local;
        henka_gizmo_model nonuniform_model = model;
        henka_gizmo_drag_state nonuniform_drag;
        nonuniform_model.target_transform.scale = (henka_vec3){2.0f, 3.0f, -4.0f};
        nonuniform_model.mouse_local = (henka_vec2){center.x + 2.0f, center.y};
        HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&nonuniform_model, &hit) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hit.hit && hit.type == HENKA_GIZMO_HANDLE_SCALE_UNIFORM);
        HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&nonuniform_model, &hit, &nonuniform_drag) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
            &nonuniform_drag, nonuniform_drag.drag_start_mouse_local, &snap, &transformed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.x, 2.0f, 0.001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.y, 3.0f, 0.001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.z, -4.0f, 0.001f);
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(&nonuniform_drag,
            (henka_vec2){nonuniform_drag.drag_start_mouse_local.x + 14.0f,
                         nonuniform_drag.drag_start_mouse_local.y},
            &snap, &transformed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.x, 4.0f, 0.001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.y, 6.0f, 0.001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.z, -8.0f, 0.001f);
    }

    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
        &drag,
        (henka_vec2){
            drag.drag_start_mouse_local.x + drag.drag_axis_screen_direction.x * 32.0f,
            drag.drag_start_mouse_local.y + drag.drag_axis_screen_direction.y * 32.0f},
        &snap,
        &transformed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(transformed.scale.x != transform.scale.x);
    memset(&request, 0, sizeof(request));
    request.command = HENKA_ACTION_COMMAND_SET_SCALE;
    request.params.set_scale.entity = cube;
    request.params.set_scale.scale = transformed.scale;
    HENKA_TEST_ASSERT(henka_action_execute(actions, &request, &action_result) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(action_result.success);

    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, cube, &transform) == HENKA_SUCCESS);
    scale_camera = camera;
    scale_camera.position = (henka_vec3){3.0f, 3.0f, 4.5f};
    HENKA_TEST_ASSERT(henka_camera_look_at(&scale_camera, transform.position));
    for (axis = HENKA_GIZMO_AXIS_X; axis <= HENKA_GIZMO_AXIS_Z; ++axis)
    {
        size_t axis_handle_index;
        size_t scale_overlay_index;
        bool found_axis_overlay;

        HENKA_TEST_ASSERT(henka_gizmo_build_model(
            &scale_camera,
            viewport,
            cube,
            transform,
            HENKA_GIZMO_MODE_SCALE,
            (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
            1.0f,
            &model) == HENKA_SUCCESS);
        for (axis_handle_index = 0U;
             axis_handle_index < model.handle_count &&
                 (model.handles[axis_handle_index].type != HENKA_GIZMO_HANDLE_SCALE_AXIS ||
                  model.handles[axis_handle_index].axis != axis);
             ++axis_handle_index)
        {
        }
        HENKA_TEST_ASSERT(axis_handle_index < model.handle_count);
        HENKA_TEST_ASSERT(model.handles[axis_handle_index].visible);
        screen_point = (henka_vec2){
            (model.handles[axis_handle_index].screen_start.x +
                model.handles[axis_handle_index].screen_end.x) * 0.5f,
            (model.handles[axis_handle_index].screen_start.y +
                model.handles[axis_handle_index].screen_end.y) * 0.5f};
        HENKA_TEST_ASSERT(henka_gizmo_build_model(
            &scale_camera,
            viewport,
            cube,
            transform,
            HENKA_GIZMO_MODE_SCALE,
            (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
            1.0f,
            &model) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hit.hit);
        HENKA_TEST_ASSERT(hit.type == HENKA_GIZMO_HANDLE_SCALE_AXIS);
        HENKA_TEST_ASSERT(hit.axis == axis);
        HENKA_TEST_ASSERT(henka_gizmo_build_overlay_model(&model, &overlay) == HENKA_SUCCESS);
        found_axis_overlay = false;
        for (scale_overlay_index = 0U; scale_overlay_index < overlay.primitive_count; ++scale_overlay_index)
        {
            if (overlay.primitives[scale_overlay_index].visible &&
                overlay.primitives[scale_overlay_index].handle_type == HENKA_GIZMO_HANDLE_SCALE_AXIS &&
                overlay.primitives[scale_overlay_index].axis == axis)
            {
                found_axis_overlay = true;
                break;
            }
        }
        HENKA_TEST_ASSERT(found_axis_overlay);
        HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
        transformed = transform;
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
            &drag,
            (henka_vec2){
                drag.drag_start_mouse_local.x + drag.drag_axis_screen_direction.x * 20.0f,
                drag.drag_start_mouse_local.y + drag.drag_axis_screen_direction.y * 20.0f},
            &snap,
            &transformed) == HENKA_SUCCESS);
        if (axis == HENKA_GIZMO_AXIS_X)
        {
            HENKA_TEST_ASSERT(transformed.scale.x != transform.scale.x);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.y, transform.scale.y, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.z, transform.scale.z, 0.0001f);
        }
        else if (axis == HENKA_GIZMO_AXIS_Y)
        {
            HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.x, transform.scale.x, 0.0001f);
            HENKA_TEST_ASSERT(transformed.scale.y != transform.scale.y);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.z, transform.scale.z, 0.0001f);
        }
        else
        {
            HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.x, transform.scale.x, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.y, transform.scale.y, 0.0001f);
            HENKA_TEST_ASSERT(transformed.scale.z != transform.scale.z);
        }

        memset(&request, 0, sizeof(request));
        request.command = HENKA_ACTION_COMMAND_SET_SCALE;
        request.params.set_scale.entity = cube;
        request.params.set_scale.scale = transformed.scale;
        HENKA_TEST_ASSERT(henka_action_execute(actions, &request, &action_result) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(action_result.success);
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, cube, &transform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.scale.x, transformed.scale.x, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.scale.y, transformed.scale.y, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.scale.z, transformed.scale.z, 0.0001f);
    }

    transform.rotation = henka_quat_from_axis_angle(
        (henka_vec3){0.0f, 0.0f, 1.0f},
        90.0f * HENKA_DEG_TO_RAD);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &scale_camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_SCALE,
        (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
        1.0f,
        &model) == HENKA_SUCCESS);
    for (handle_index = 0U; handle_index < model.handle_count; ++handle_index)
    {
        if (model.handles[handle_index].type == HENKA_GIZMO_HANDLE_SCALE_AXIS &&
            model.handles[handle_index].axis == HENKA_GIZMO_AXIS_X)
        {
            break;
        }
    }
    HENKA_TEST_ASSERT(handle_index < model.handle_count);
    expected_axis_direction = henka_quat_rotate_vec3(
        transform.rotation,
        (henka_vec3){1.0f, 0.0f, 0.0f});
    actual_axis_direction = henka_vec3_normalize(henka_vec3_subtract(
        model.handles[handle_index].world_end,
        model.handles[handle_index].world_start));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(actual_axis_direction.x, expected_axis_direction.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(actual_axis_direction.y, expected_axis_direction.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(actual_axis_direction.z, expected_axis_direction.z, 0.0001f);

    {
        henka_gizmo_axis rotated_axis;
        henka_gizmo_snap_settings unsnapped = snap;
        henka_transform rotated_transform = transform;

        rotated_transform.scale = (henka_vec3){1.25f, 0.75f, 1.5f};
        unsnapped.enabled = false;
        for (rotated_axis = HENKA_GIZMO_AXIS_X;
             rotated_axis <= HENKA_GIZMO_AXIS_Z;
             rotated_axis = (henka_gizmo_axis)(rotated_axis + 1))
        {
            size_t rotated_handle_index;
            henka_vec2 rotated_handle_center;

            HENKA_TEST_ASSERT(henka_gizmo_build_model(
                &scale_camera,
                viewport,
                cube,
                rotated_transform,
                HENKA_GIZMO_MODE_SCALE,
                (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
                1.0f,
                &model) == HENKA_SUCCESS);
            for (rotated_handle_index = 0U;
                 rotated_handle_index < model.handle_count &&
                     (model.handles[rotated_handle_index].type != HENKA_GIZMO_HANDLE_SCALE_AXIS ||
                      model.handles[rotated_handle_index].axis != rotated_axis);
                 ++rotated_handle_index)
            {
            }
            HENKA_TEST_ASSERT(rotated_handle_index < model.handle_count);
            rotated_handle_center = (henka_vec2){
                (model.handles[rotated_handle_index].screen_start.x +
                    model.handles[rotated_handle_index].screen_end.x) * 0.5f,
                (model.handles[rotated_handle_index].screen_start.y +
                    model.handles[rotated_handle_index].screen_end.y) * 0.5f};
            HENKA_TEST_ASSERT(henka_gizmo_build_model(
                &scale_camera,
                viewport,
                cube,
                rotated_transform,
                HENKA_GIZMO_MODE_SCALE,
                (henka_vec2){
                    (float)viewport.x + rotated_handle_center.x,
                    (float)viewport.y + rotated_handle_center.y},
                1.0f,
                &model) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(hit.hit && hit.type == HENKA_GIZMO_HANDLE_SCALE_AXIS);
            HENKA_TEST_ASSERT(hit.axis == rotated_axis);
            HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);

            transformed = rotated_transform;
            HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
                &drag,
                (henka_vec2){
                    drag.drag_start_mouse_local.x + drag.drag_axis_screen_direction.x * 20.0f,
                    drag.drag_start_mouse_local.y + drag.drag_axis_screen_direction.y * 20.0f},
                &unsnapped,
                &transformed) == HENKA_SUCCESS);
            if (rotated_axis == HENKA_GIZMO_AXIS_X)
            {
                HENKA_TEST_ASSERT(transformed.scale.x != rotated_transform.scale.x);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.y, rotated_transform.scale.y, 0.0001f);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.z, rotated_transform.scale.z, 0.0001f);
            }
            else if (rotated_axis == HENKA_GIZMO_AXIS_Y)
            {
                HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.x, rotated_transform.scale.x, 0.0001f);
                HENKA_TEST_ASSERT(transformed.scale.y != rotated_transform.scale.y);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.z, rotated_transform.scale.z, 0.0001f);
            }
            else
            {
                HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.x, rotated_transform.scale.x, 0.0001f);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.y, rotated_transform.scale.y, 0.0001f);
                HENKA_TEST_ASSERT(transformed.scale.z != rotated_transform.scale.z);
            }
        }
    }

    {
        henka_transform small_negative_transform = transform;
        henka_gizmo_snap_settings unsnapped = snap;
        henka_vec2 small_scale_pointer;
        size_t scale_axis_index;

        small_negative_transform.scale.x = -0.1f;
        HENKA_TEST_ASSERT(henka_gizmo_build_model(
            &scale_camera,
            viewport,
            cube,
            small_negative_transform,
            HENKA_GIZMO_MODE_SCALE,
            (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
            1.0f,
            &model) == HENKA_SUCCESS);
        for (scale_axis_index = 0U; scale_axis_index < model.handle_count; ++scale_axis_index)
        {
            if (model.handles[scale_axis_index].type == HENKA_GIZMO_HANDLE_SCALE_AXIS &&
                model.handles[scale_axis_index].axis == HENKA_GIZMO_AXIS_X)
            {
                break;
            }
        }
        HENKA_TEST_ASSERT(scale_axis_index < model.handle_count);
        screen_point = (henka_vec2){
            (model.handles[scale_axis_index].screen_start.x +
                model.handles[scale_axis_index].screen_end.x) * 0.5f,
            (model.handles[scale_axis_index].screen_start.y +
                model.handles[scale_axis_index].screen_end.y) * 0.5f};
        HENKA_TEST_ASSERT(henka_gizmo_build_model(
            &scale_camera,
            viewport,
            cube,
            small_negative_transform,
            HENKA_GIZMO_MODE_SCALE,
            (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
            1.0f,
            &model) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hit.hit && hit.type == HENKA_GIZMO_HANDLE_SCALE_AXIS);
        HENKA_TEST_ASSERT(hit.axis == HENKA_GIZMO_AXIS_X);
        HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
        unsnapped.enabled = false;
        small_scale_pointer = (henka_vec2){
            drag.drag_center_screen.x +
                drag.drag_axis_screen_direction.x * drag.drag_start_projection * 0.01f,
            drag.drag_center_screen.y +
                drag.drag_axis_screen_direction.y * drag.drag_start_projection * 0.01f};
        transformed = small_negative_transform;
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
            &drag,
            small_scale_pointer,
            &unsnapped,
            &transformed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.x, -0.01f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.y, small_negative_transform.scale.y, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(transformed.scale.z, small_negative_transform.scale.z, 0.0001f);
    }

    {
        henka_gizmo_drag_state overflow_drag;
        henka_transform overflow_transform = henka_transform_identity();
        henka_transform unchanged_transform = henka_transform_identity();

        memset(&overflow_drag, 0, sizeof(overflow_drag));
        overflow_drag.dragging = true;
        overflow_drag.active_mode = HENKA_GIZMO_MODE_SCALE;
        overflow_drag.active_axis = HENKA_GIZMO_AXIS_X;
        overflow_drag.drag_start_transform = overflow_transform;
        overflow_drag.drag_start_transform.scale.x = 3.0e38f;
        overflow_drag.drag_axis_screen_direction = (henka_vec2){1.0f, 0.0f};
        overflow_drag.drag_start_projection = 1.0f;
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
            &overflow_drag,
            (henka_vec2){2.0f, 0.0f},
            NULL,
            &unchanged_transform) == HENKA_ERROR_NUMERIC_RANGE);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.position.x, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.position.y, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.position.z, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.rotation.x, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.rotation.y, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.rotation.z, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.rotation.w, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.scale.x, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.scale.y, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.scale.z, 1.0f, 0.0001f);

        overflow_drag.active_axis = HENKA_GIZMO_AXIS_UNIFORM;
        overflow_drag.drag_start_transform.scale = (henka_vec3){3.0e38f, 3.0e38f, 3.0e38f};
        unchanged_transform = henka_transform_identity();
        HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
            &overflow_drag,
            (henka_vec2){2.0f, 0.0f},
            NULL,
            &unchanged_transform) == HENKA_ERROR_NUMERIC_RANGE);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.position.x, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.position.y, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.position.z, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.rotation.x, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.rotation.y, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.rotation.z, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.rotation.w, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.scale.x, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.scale.y, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged_transform.scale.z, 1.0f, 0.0001f);
    }

    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_ROTATE,
        (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
        1.0f,
        &model) == HENKA_SUCCESS);
    for (handle_index = 0U; handle_index < model.handle_count; ++handle_index)
    {
        if (model.handles[handle_index].type == HENKA_GIZMO_HANDLE_ROTATE_RING &&
            model.handles[handle_index].axis == HENKA_GIZMO_AXIS_Y)
        {
            screen_point = model.handles[handle_index].points[0];
            break;
        }
    }
    HENKA_TEST_ASSERT(handle_index < model.handle_count);
    HENKA_TEST_ASSERT(henka_gizmo_build_model(
        &camera,
        viewport,
        cube,
        transform,
        HENKA_GIZMO_MODE_ROTATE,
        (henka_vec2){(float)viewport.x + screen_point.x, (float)viewport.y + screen_point.y},
        1.0f,
        &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_hit_test_model(&model, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit);
    HENKA_TEST_ASSERT(hit.type == HENKA_GIZMO_HANDLE_ROTATE_RING);
    HENKA_TEST_ASSERT(henka_gizmo_build_overlay_model(&model, &overlay) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(overlay.primitive_count == model.handle_count);
    overlay_index = 0U;
    while (overlay_index < overlay.primitive_count &&
        !(overlay.primitives[overlay_index].axis == HENKA_GIZMO_AXIS_Y &&
            overlay.primitives[overlay_index].handle_type == HENKA_GIZMO_HANDLE_ROTATE_RING))
    {
        overlay_index += 1U;
    }
    HENKA_TEST_ASSERT(overlay_index < overlay.primitive_count);
    HENKA_TEST_ASSERT(overlay.primitives[overlay_index].type == HENKA_GIZMO_OVERLAY_PRIMITIVE_POLYLINE);
    HENKA_TEST_ASSERT(overlay.primitives[overlay_index].point_count == model.handles[handle_index].point_count);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(overlay.primitives[overlay_index].points[0].x, model.handles[handle_index].points[0].x, 0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        overlay.primitives[overlay_index].points[overlay.primitives[overlay_index].point_count - 1U].y,
        model.handles[handle_index].points[model.handles[handle_index].point_count - 1U].y,
        0.001f);
    HENKA_TEST_ASSERT(henka_gizmo_begin_drag(&model, &hit, &drag) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_gizmo_apply_drag_to_transform(
        &drag,
        (henka_vec2){
            drag.drag_center_screen.x + 20.0f,
            drag.drag_center_screen.y - 60.0f},
        &snap,
        &transformed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(transformed.rotation.w != transform.rotation.w);
    memset(&request, 0, sizeof(request));
    request.command = HENKA_ACTION_COMMAND_SET_ROTATION;
    request.params.set_rotation.entity = cube;
    request.params.set_rotation.rotation = transformed.rotation;
    HENKA_TEST_ASSERT(henka_action_execute(actions, &request, &action_result) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(action_result.success);

    henka_action_context_destroy(actions);
    henka_scene_destroy(scene);
}
