#include "test_suite.h"

#include <henka/camera.h>
#include <henka/core.h>

#include "../engine/src/renderer/temporal_camera_policy.h"

#include <float.h>
#include <math.h>

static void camera_hardening_side_is_world_x(void)
{
    henka_camera camera =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            16.0f / 9.0f,
            0.1f,
            500.0f);

    henka_vec3 forward;

    HENKA_TEST_ASSERT(
        henka_camera_apply_preset(
            &camera,
            HENKA_CAMERA_PRESET_SIDE_2_5D,
            (henka_vec3){0.0f, 0.0f, 0.0f}) ==
        HENKA_SUCCESS);

    forward =
        henka_camera_get_forward(&camera);

    HENKA_TEST_ASSERT(
        fabsf(fabsf(forward.x) - 1.0f) <=
        0.0001f);

    HENKA_TEST_ASSERT(
        fabsf(forward.y) <= 0.0001f);

    HENKA_TEST_ASSERT(
        fabsf(forward.z) <= 0.0001f);
}

static void camera_hardening_ortho_fit_is_view_aware(void)
{
    henka_camera camera =
        henka_camera_create_orthographic(
            100.0f,
            1.0f,
            0.1f,
            500.0f);

    const henka_bounds bounds =
    {
        {0.0f, 0.0f, 0.0f},
        {8.0f, 1.0f, 1.0f}
    };

    HENKA_TEST_ASSERT(
        henka_camera_frame_bounds(
            &camera,
            bounds,
            0.0f,
            0.0f));

    HENKA_TEST_ASSERT(
        camera.orthographic_height > 2.0f);

    HENKA_TEST_ASSERT(
        camera.orthographic_height < 5.0f);
}

static void camera_hardening_ortho_focus_reframes(void)
{
    henka_camera camera =
        henka_camera_create_orthographic(
            100.0f,
            1.0f,
            0.1f,
            500.0f);

    const henka_bounds bounds =
    {
        {3.0f, 2.0f, -4.0f},
        {8.0f, 1.0f, 1.0f}
    };

    camera.yaw_radians = 0.0f;
    camera.pitch_radians = 0.0f;

    HENKA_TEST_ASSERT(
        henka_camera_focus_on_bounds(
            &camera,
            bounds));

    HENKA_TEST_ASSERT(
        camera.orthographic_height < 5.0f);
}

static void camera_hardening_orbit_yaw_is_bounded(void)
{
    henka_camera camera =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            1.0f,
            0.1f,
            500.0f);

    HENKA_TEST_ASSERT(
        henka_camera_orbit_target(
            &camera,
            (henka_vec3){0.0f, 0.0f, 0.0f},
            HENKA_PI * 1000.0f + 0.37f,
            0.0f));

    HENKA_TEST_ASSERT(
        camera.yaw_radians >= -HENKA_PI);

    HENKA_TEST_ASSERT(
        camera.yaw_radians <= HENKA_PI);
}

static void camera_hardening_mouse_yaw_is_bounded(void)
{
    henka_camera camera =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            1.0f,
            0.1f,
            500.0f);

    henka_camera_apply_mouse_look(
        &camera,
        HENKA_PI * 1000.0f + 0.27f,
        0.0f);

    HENKA_TEST_ASSERT(
        camera.yaw_radians >= -HENKA_PI);

    HENKA_TEST_ASSERT(
        camera.yaw_radians <= HENKA_PI);
}

static void camera_hardening_all_presets_fit_bounds(void)
{
    const int width = 1280;
    const int height = 720;

    const henka_bounds bounds =
    {
        {2.0f, 4.0f, -3.0f},
        {1.5f, 5.0f, 2.0f}
    };

    int preset_index;

    for (preset_index = 0;
         preset_index <
            (int)HENKA_CAMERA_PRESET_COUNT;
         ++preset_index)
    {
        henka_camera camera =
            henka_camera_create_perspective(
                60.0f * HENKA_DEG_TO_RAD,
                (float)width / (float)height,
                0.1f,
                500.0f);

        henka_vec2 center_screen;
        float center_depth;
        int x_sign;
        int y_sign;
        int z_sign;

        const henka_camera_preset preset =
            (henka_camera_preset)preset_index;

        HENKA_TEST_ASSERT(
            henka_camera_apply_preset(
                &camera,
                preset,
                bounds.center) ==
            HENKA_SUCCESS);

        HENKA_TEST_ASSERT(
            henka_camera_frame_bounds(
                &camera,
                bounds,
                camera.yaw_radians,
                camera.pitch_radians));

        HENKA_TEST_ASSERT(
            henka_camera_world_to_screen(
                &camera,
                width,
                height,
                bounds.center,
                &center_screen,
                &center_depth) ==
            HENKA_SUCCESS);

        HENKA_TEST_ASSERT(
            fabsf(
                center_screen.x -
                (float)width * 0.5f) <=
            1.0f);

        HENKA_TEST_ASSERT(
            fabsf(
                center_screen.y -
                (float)height * 0.5f) <=
            1.0f);

        for (x_sign = -1;
             x_sign <= 1;
             x_sign += 2)
        {
            for (y_sign = -1;
                 y_sign <= 1;
                 y_sign += 2)
            {
                for (z_sign = -1;
                     z_sign <= 1;
                     z_sign += 2)
                {
                    henka_vec3 corner =
                    {
                        bounds.center.x +
                            bounds.extents.x *
                            (float)x_sign,

                        bounds.center.y +
                            bounds.extents.y *
                            (float)y_sign,

                        bounds.center.z +
                            bounds.extents.z *
                            (float)z_sign
                    };

                    henka_vec2 screen;
                    float depth;

                    HENKA_TEST_ASSERT(
                        henka_camera_world_to_screen(
                            &camera,
                            width,
                            height,
                            corner,
                            &screen,
                            &depth) ==
                        HENKA_SUCCESS);

                    HENKA_TEST_ASSERT(
                        screen.x >= 0.0f &&
                        screen.x <= (float)width);

                    HENKA_TEST_ASSERT(
                        screen.y >= 0.0f &&
                        screen.y <= (float)height);
                }
            }
        }
    }
}

static void camera_hardening_temporal_angle_wraps(void)
{
    henka_camera previous =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            1.0f,
            0.1f,
            500.0f);

    henka_camera current = previous;
    henka_temporal_camera_motion motion;

    previous.yaw_radians =
        HENKA_PI - 0.01f;

    current.yaw_radians =
        -HENKA_PI + 0.01f;

    HENKA_TEST_ASSERT(
        henka_temporal_camera_measure(
            &previous,
            &current,
            &motion));

    HENKA_TEST_ASSERT(
        motion.angle_delta < 0.05f);
}

static void camera_hardening_temporal_detects_roll(void)
{
    henka_camera previous =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            1.0f,
            0.1f,
            500.0f);

    henka_camera current = previous;
    henka_temporal_camera_motion motion;

    current.roll_radians = 0.2f;

    HENKA_TEST_ASSERT(
        henka_temporal_camera_measure(
            &previous,
            &current,
            &motion));

    HENKA_TEST_ASSERT(
        motion.angle_delta > 0.19f);
}

static void camera_hardening_ortho_never_temporal_jitters(void)
{
    HENKA_TEST_ASSERT(
        !henka_temporal_camera_should_jitter(
            true,
            true,
            true,
            HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC,
            true,
            false,
            false));
}

static void camera_hardening_projection_only_change_does_not_jitter(void)
{
    henka_camera previous =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            1.0f,
            0.1f,
            500.0f);

    henka_camera current = previous;
    henka_temporal_camera_motion motion;

    current.aspect_ratio = 1.001f;

    HENKA_TEST_ASSERT(
        henka_temporal_camera_measure(
            &previous,
            &current,
            &motion));

    HENKA_TEST_ASSERT(
        !henka_temporal_camera_transform_is_moving(
            &motion));

    HENKA_TEST_ASSERT(
        !henka_temporal_camera_should_jitter(
            true,
            true,
            true,
            current.projection_mode,
            false,
            false,
            false));
}

static void camera_hardening_cut_never_jitters(void)
{
    HENKA_TEST_ASSERT(
        !henka_temporal_camera_should_jitter(
            true,
            true,
            true,
            HENKA_CAMERA_PROJECTION_PERSPECTIVE,
            true,
            false,
            true));
}

static void camera_hardening_perspective_motion_can_jitter(void)
{
    HENKA_TEST_ASSERT(
        henka_temporal_camera_should_jitter(
            true,
            true,
            true,
            HENKA_CAMERA_PROJECTION_PERSPECTIVE,
            true,
            false,
            false));
}

static void camera_hardening_off_axis_sphere_projection_is_rectilinear(void)
{
    /* The points below are the analytic tangent-circle extrema for unit
     * spheres centered at (0, 0, -8) and (+/-3, +/-2, -8).  Their literal
     * pixel bounds independently protect Henka's vertical-FOV, aspect, and
     * rectilinear projection convention.  Off-axis spheres are expected to
     * project about 3.66 percent wider than tall at this framing. */
    const int width = 1920;
    const int height = 1080;
    henka_camera camera =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            (float)width / (float)height,
            0.1f,
            500.0f);
    henka_vec2 center_left;
    henka_vec2 center_right;
    henka_vec2 center_top;
    henka_vec2 center_bottom;
    float center_width;
    float center_height;
    int x_sign;
    int y_sign;

    camera.position = (henka_vec3){0.0f, 0.0f, 0.0f};
    camera.yaw_radians = -HENKA_PI * 0.5f;
    camera.pitch_radians = 0.0f;
    camera.roll_radians = 0.0f;

    HENKA_TEST_ASSERT(henka_camera_world_to_screen(
        &camera, width, height,
        (henka_vec3){-0.992156742f, 0.0f, -7.875f},
        &center_left, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(
        &camera, width, height,
        (henka_vec3){0.992156742f, 0.0f, -7.875f},
        &center_right, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(
        &camera, width, height,
        (henka_vec3){0.0f, 0.992156742f, -7.875f},
        &center_top, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(
        &camera, width, height,
        (henka_vec3){0.0f, -0.992156742f, -7.875f},
        &center_bottom, NULL) == HENKA_SUCCESS);
    center_width = center_right.x - center_left.x;
    center_height = center_bottom.y - center_top.y;
    HENKA_TEST_ASSERT_FLOAT_CLOSE(center_width, 235.675321f, 0.01f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(center_height, 235.675321f, 0.01f);

    for (x_sign = -1; x_sign <= 1; x_sign += 2)
    {
        for (y_sign = -1; y_sign <= 1; y_sign += 2)
        {
            henka_vec2 horizontal_outward;
            henka_vec2 horizontal_inward;
            henka_vec2 vertical_outward;
            henka_vec2 vertical_inward;
            float projected_width;
            float projected_height;

            HENKA_TEST_ASSERT(henka_camera_world_to_screen(
                &camera, width, height,
                (henka_vec3){
                    (float)x_sign * 3.888800581f,
                    (float)y_sign * 1.999975722f,
                    -7.541705852f},
                &horizontal_outward, NULL) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_camera_world_to_screen(
                &camera, width, height,
                (henka_vec3){
                    (float)x_sign * 2.029011629f,
                    (float)y_sign * 1.999975722f,
                    -8.239126709f},
                &horizontal_inward, NULL) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_camera_world_to_screen(
                &camera, width, height,
                (henka_vec3){
                    (float)x_sign * 2.999978287f,
                    (float)y_sign * 2.933573766f,
                    -7.641614701f},
                &vertical_outward, NULL) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_camera_world_to_screen(
                &camera, width, height,
                (henka_vec3){
                    (float)x_sign * 2.999979013f,
                    (float)y_sign * 1.007606503f,
                    -8.123106244f},
                &vertical_inward, NULL) == HENKA_SUCCESS);

            projected_width = fabsf(
                horizontal_outward.x - horizontal_inward.x);
            projected_height = fabsf(
                vertical_outward.y - vertical_inward.y);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(projected_width, 251.947513f, 0.02f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(projected_height, 243.041944f, 0.02f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(
                projected_width / projected_height,
                1.036642106f,
                0.0002f);
        }
    }
}

static void camera_hardening_rejects_nonfinite_projection_math(void)
{
    henka_camera perspective =
        henka_camera_create_perspective(
            0.002f,
            FLT_MIN,
            0.1f,
            500.0f);
    henka_camera orthographic =
        henka_camera_create_orthographic(
            FLT_MAX,
            FLT_MAX,
            0.1f,
            500.0f);
    henka_mat4 perspective_projection;
    henka_mat4 orthographic_projection;

    HENKA_TEST_ASSERT(!henka_camera_is_valid(&perspective));
    HENKA_TEST_ASSERT(!henka_camera_is_valid(&orthographic));
    perspective_projection = henka_camera_get_projection_matrix(&perspective);
    orthographic_projection = henka_camera_get_projection_matrix(&orthographic);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(perspective_projection.m[0], 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(perspective_projection.m[5], 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(perspective_projection.m[10], 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(perspective_projection.m[15], 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(orthographic_projection.m[0], 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(orthographic_projection.m[5], 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(orthographic_projection.m[10], 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(orthographic_projection.m[15], 1.0f, 0.0001f);
}

static void camera_hardening_rejects_degenerate_view_math(void)
{
    henka_camera camera =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            1.0f,
            0.1f,
            500.0f);
    henka_mat4 view;
    int index;

    camera.position = (henka_vec3){FLT_MAX, FLT_MAX, FLT_MAX};

    HENKA_TEST_ASSERT(!henka_camera_is_valid(&camera));

    view = henka_camera_get_view_matrix(&camera);
    for (index = 0; index < 16; ++index)
    {
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            view.m[index],
            index % 5 == 0 ? 1.0f : 0.0f,
            0.0001f);
    }
}

static void camera_hardening_static_history_can_jitter(void)
{
    HENKA_TEST_ASSERT(
        henka_temporal_camera_should_jitter(
            true,
            true,
            true,
            HENKA_CAMERA_PROJECTION_PERSPECTIVE,
            false,
            true,
            false));
}

static void camera_hardening_scene_changes_invalidate_history(void)
{
    HENKA_TEST_ASSERT(
        !henka_temporal_history_requires_scene_reset(
            false,
            true,
            0U,
            1U));

    HENKA_TEST_ASSERT(
        !henka_temporal_history_requires_scene_reset(
            true,
            false,
            7U,
            7U));

    HENKA_TEST_ASSERT(
        henka_temporal_history_requires_scene_reset(
            true,
            false,
            7U,
            8U));

    HENKA_TEST_ASSERT(
        henka_temporal_history_requires_scene_reset(
            true,
            true,
            7U,
            7U));
}

static void camera_hardening_history_commit_requires_rendered_post_processing(void)
{
    HENKA_TEST_ASSERT(
        henka_temporal_history_should_commit(
            true,
            true,
            640,
            360,
            640,
            360));

    HENKA_TEST_ASSERT(
        !henka_temporal_history_should_commit(
            false,
            true,
            640,
            360,
            640,
            360));

    HENKA_TEST_ASSERT(
        !henka_temporal_history_should_commit(
            true,
            true,
            640,
            360,
            1280,
            720));

    HENKA_TEST_ASSERT(
        !henka_temporal_history_should_commit(
            true,
            false,
            640,
            360,
            640,
            360));
}

static void camera_hardening_inactive_projection_values_are_ignored(void)
{
    henka_camera previous;
    henka_camera current;
    henka_temporal_camera_motion motion;

    previous =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            1.0f,
            0.1f,
            500.0f);

    current = previous;
    current.orthographic_height += 100.0f;

    HENKA_TEST_ASSERT(
        henka_temporal_camera_measure(
            &previous,
            &current,
            &motion));

    HENKA_TEST_ASSERT(
        motion.projection_delta <= 0.000001f);

    previous =
        henka_camera_create_orthographic(
            8.0f,
            1.0f,
            0.1f,
            500.0f);

    current = previous;
    current.field_of_view_radians += 0.5f;

    HENKA_TEST_ASSERT(
        henka_temporal_camera_measure(
            &previous,
            &current,
            &motion));

    HENKA_TEST_ASSERT(
        motion.projection_delta <= 0.000001f);
}

static void camera_hardening_large_angle_is_cut(void)
{
    henka_camera previous =
        henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            1.0f,
            0.1f,
            500.0f);

    henka_camera current = previous;
    henka_temporal_camera_motion motion;

    current.yaw_radians += 0.40f;

    HENKA_TEST_ASSERT(
        henka_temporal_camera_measure(
            &previous,
            &current,
            &motion));

    HENKA_TEST_ASSERT(
        henka_temporal_camera_is_cut(
            &motion));
}

static void camera_hardening_translation_preserves_view_axes(void)
{
    henka_camera camera = henka_camera_create_perspective(1.0f, 1.0f, 0.1f, 500.0f);
    camera.position = (henka_vec3){65536.0f, 65536.0f, 65536.0f};
    camera.yaw_radians = 0.37f;
    camera.roll_radians = 0.2f;
    henka_ray ray;
    HENKA_TEST_ASSERT(henka_camera_screen_point_to_ray(
        &camera, 800, 600, (henka_vec2){400.0f, 300.0f}, &ray) == HENKA_SUCCESS);
    const henka_mat4 view = henka_camera_get_view_matrix(&camera);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(-view.m[2], ray.direction.x, 0.000001);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(-view.m[6], ray.direction.y, 0.000001);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(-view.m[10], ray.direction.z, 0.000001);
}

static void camera_hardening_large_yaw_retains_mouse_delta(void)
{
    henka_camera camera = henka_camera_create_perspective(1.0f, 1.0f, 0.1f, 500.0f);
    camera.yaw_radians = 1.0e8f;
    const float initial = atan2f(sinf(camera.yaw_radians), cosf(camera.yaw_radians));
    henka_camera_apply_mouse_look(&camera, 0.125f, 0.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.yaw_radians, initial + 0.125f, 0.000001);
}

static void camera_hardening_temporal_extreme_rotations(void)
{
    henka_camera previous = henka_camera_create_perspective(1.0f, 1.0f, 0.1f, 500.0f);
    henka_camera current = previous;
    henka_temporal_camera_motion motion;
    previous.yaw_radians = FLT_MAX;
    current.yaw_radians = -FLT_MAX;
    HENKA_TEST_ASSERT(henka_temporal_camera_measure(&previous, &current, &motion));
    HENKA_TEST_ASSERT(henka_temporal_camera_is_cut(&motion));
    previous.yaw_radians = current.yaw_radians = 0.0f;
    previous.roll_radians = 1.0e8f;
    current.roll_radians = atan2f(sinf(previous.roll_radians), cosf(previous.roll_radians));
    HENKA_TEST_ASSERT(henka_temporal_camera_measure(&previous, &current, &motion));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(motion.angle_delta, 0.0f, 0.000001);
}

static void camera_hardening_idle_mouse_preserves_top_view(void)
{
    henka_camera camera = henka_camera_create_orthographic(8.0f, 1.0f, 0.1f, 100.0f);
    HENKA_TEST_ASSERT(henka_camera_apply_preset(
        &camera, HENKA_CAMERA_PRESET_TOP_DOWN_2_5D, (henka_vec3){0}) == HENKA_SUCCESS);
    const henka_camera before = camera;
    henka_camera_apply_mouse_look(&camera, 0.0f, 0.0f);
    HENKA_TEST_ASSERT(henka_camera_equal(&before, &camera));
}

static void camera_rejects_invalid_resize(void)
{
    henka_camera camera = henka_camera_create_orthographic(8.0f, 1.0f, 0.1f, 500.0f);
    const henka_camera before = camera;
    henka_camera_set_aspect_ratio(&camera, FLT_MAX);
    HENKA_TEST_ASSERT(henka_camera_equal(&camera, &before));
    henka_camera_set_aspect_ratio(&camera, 2.0f);
    HENKA_TEST_ASSERT(camera.aspect_ratio == 2.0f);
}

static void camera_rejects_invalid_zoom(void)
{
    henka_camera camera = henka_camera_create_orthographic(1.0f, 4.0f, 0.1f, 500.0f);
    const henka_camera before = camera;
    HENKA_TEST_ASSERT(henka_camera_zoom_orthographic(&camera, FLT_MAX, 1.0f, FLT_MAX)
        == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_camera_equal(&camera, &before));
}

static void camera_rejects_unrepresentable_snapshot(void)
{
    henka_camera camera = henka_camera_create_perspective(0.002f, 1.0f, 0.1f, 500.0f);
    henka_camera_prepared_projection prepared = {0};
    camera.position = (henka_vec3){FLT_MAX / 4.0f, 0.0f, 0.0f};
    camera.yaw_radians = -HENKA_PI * 0.5f;
    HENKA_TEST_ASSERT(henka_camera_is_valid(&camera));
    HENKA_TEST_ASSERT(henka_camera_prepare_projection(&camera, 640, 480, &prepared)
        == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(prepared.framebuffer_width == 0 && prepared.framebuffer_height == 0);
    for (int i = 0; i < 16; ++i) HENKA_TEST_ASSERT(prepared.view_projection.m[i] == 0.0f);
}

void henka_test_camera_hardening(void)
{
    camera_rejects_invalid_resize();
    camera_rejects_invalid_zoom();
    camera_rejects_unrepresentable_snapshot();
    camera_hardening_translation_preserves_view_axes();
    camera_hardening_large_yaw_retains_mouse_delta();
    camera_hardening_temporal_extreme_rotations();
    camera_hardening_idle_mouse_preserves_top_view();
    camera_hardening_side_is_world_x();
    camera_hardening_ortho_fit_is_view_aware();
    camera_hardening_ortho_focus_reframes();
    camera_hardening_orbit_yaw_is_bounded();
    camera_hardening_mouse_yaw_is_bounded();
    camera_hardening_all_presets_fit_bounds();
    camera_hardening_off_axis_sphere_projection_is_rectilinear();
    camera_hardening_rejects_nonfinite_projection_math();
    camera_hardening_rejects_degenerate_view_math();

    camera_hardening_temporal_angle_wraps();
    camera_hardening_temporal_detects_roll();
    camera_hardening_inactive_projection_values_are_ignored();
    camera_hardening_large_angle_is_cut();
    camera_hardening_ortho_never_temporal_jitters();
    camera_hardening_projection_only_change_does_not_jitter();
    camera_hardening_cut_never_jitters();
    camera_hardening_perspective_motion_can_jitter();
    camera_hardening_static_history_can_jitter();
    camera_hardening_scene_changes_invalidate_history();
    camera_hardening_history_commit_requires_rendered_post_processing();
}
