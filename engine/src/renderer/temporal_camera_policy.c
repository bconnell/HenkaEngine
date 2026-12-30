#include "temporal_camera_policy.h"

#include <math.h>
#include <stddef.h>

#include <henka/core.h>

static float henka_temporal_angle_delta(
    float previous,
    float current)
{
    /* Reduce each large angle before subtracting. A float difference can
     * overflow or discard the smaller rotation before wrapping. */
    if (fabsf(previous) > HENKA_PI)
        previous = atan2f(sinf(previous), cosf(previous));
    if (fabsf(current) > HENKA_PI)
        current = atan2f(sinf(current), cosf(current));

    const float delta = fabsf(current - previous);
    return delta > HENKA_PI ? 2.0f * HENKA_PI - delta : delta;
}

bool henka_temporal_camera_measure(
    const henka_camera* previous,
    const henka_camera* current,
    henka_temporal_camera_motion* out_motion)
{
    float angle_delta;
    float pitch_delta;
    float position_delta;
    float projection_delta;
    float roll_delta;
    float yaw_delta;

    if (out_motion == NULL)
    {
        return false;
    }

    *out_motion =
        (henka_temporal_camera_motion){0};

    if (previous == NULL ||
        current == NULL ||
        !henka_camera_is_valid(previous) ||
        !henka_camera_is_valid(current))
    {
        return false;
    }

    position_delta =
        henka_vec3_length(
            henka_vec3_subtract(
                current->position,
                previous->position));

    yaw_delta =
        henka_temporal_angle_delta(
            previous->yaw_radians,
            current->yaw_radians);

    pitch_delta =
        fabsf(
            current->pitch_radians -
            previous->pitch_radians);

    roll_delta =
        henka_temporal_angle_delta(
            previous->roll_radians,
            current->roll_radians);

    angle_delta =
        fmaxf(
            yaw_delta,
            fmaxf(
                pitch_delta,
                roll_delta));

    /*
     * Near/far/aspect affect both projection modes.
     *
     * FOV is active only for perspective.
     * Orthographic height is active only for orthographic.
     *
     * Comparing inactive values would manufacture camera motion
     * and can cause temporal jitter/history churn even though the
     * visible projection did not change.
     */
    projection_delta =
        fmaxf(
            fabsf(
                current->near_plane -
                previous->near_plane),
            fmaxf(
                fabsf(
                    current->far_plane -
                    previous->far_plane),
                fabsf(
                    current->aspect_ratio -
                    previous->aspect_ratio)));

    if (current->projection_mode ==
            previous->projection_mode)
    {
        if (current->projection_mode ==
            HENKA_CAMERA_PROJECTION_PERSPECTIVE)
        {
            projection_delta =
                fmaxf(
                    projection_delta,
                    fabsf(
                        current->field_of_view_radians -
                        previous->field_of_view_radians));
        }
        else
        {
            projection_delta =
                fmaxf(
                    projection_delta,
                    fabsf(
                        current->orthographic_height -
                        previous->orthographic_height));
        }
    }

    if (!isfinite(position_delta) ||
        !isfinite(angle_delta) ||
        !isfinite(projection_delta))
    {
        return false;
    }

    out_motion->position_delta =
        position_delta;

    out_motion->angle_delta =
        angle_delta;

    out_motion->projection_delta =
        projection_delta;

    out_motion->projection_mode_changed =
        current->projection_mode !=
        previous->projection_mode;

    out_motion->maximum_delta =
        fmaxf(
            position_delta,
            fmaxf(
                angle_delta,
                projection_delta));

    return true;
}

bool henka_temporal_camera_is_static(
    const henka_temporal_camera_motion* motion)
{
    return motion != NULL &&
        !motion->projection_mode_changed &&
        motion->position_delta <= 0.000001f &&
        motion->angle_delta <= 0.000001f &&
        motion->projection_delta <= 0.000001f;
}

bool henka_temporal_camera_transform_is_moving(
    const henka_temporal_camera_motion* motion)
{
    return motion != NULL &&
        (motion->position_delta > 0.000001f ||
         motion->angle_delta > 0.000001f);
}

bool henka_temporal_camera_is_cut(
    const henka_temporal_camera_motion* motion)
{
    if (motion == NULL)
    {
        return false;
    }

    /*
     * These quantities have different units.  Do not compare
     * metres/world units, radians, and projection scale against
     * one shared threshold.
     */
    return
        motion->projection_mode_changed ||
        motion->position_delta > 0.75f ||
        motion->angle_delta > 0.35f ||
        motion->projection_delta > 0.20f;
}

bool henka_temporal_camera_should_jitter(
    bool rendered,
    bool hdr_presentation,
    bool history_ready,
    henka_camera_projection_mode projection_mode,
    bool camera_transform_moving,
    bool camera_static,
    bool camera_cut)
{
    /* Keep the sequence alive after a discrete move so valid history can
     * accumulate on settled frames; projection-only changes still remain
     * outside the transform-driven temporal path. */
    return
        rendered &&
        hdr_presentation &&
        history_ready &&
        projection_mode ==
            HENKA_CAMERA_PROJECTION_PERSPECTIVE &&
        (camera_transform_moving || camera_static) &&
        !camera_cut;
}

bool henka_temporal_history_requires_scene_reset(
    bool previous_scene_valid,
    bool scene_identity_changed,
    uint64_t previous_content_revision,
    uint64_t content_revision)
{
    return previous_scene_valid &&
        (scene_identity_changed ||
         previous_content_revision != content_revision);
}

bool henka_temporal_history_should_commit(
    bool rendered_post_processing,
    bool history_ready,
    int history_width,
    int history_height,
    int viewport_width,
    int viewport_height)
{
    return rendered_post_processing &&
        history_ready &&
        history_width > 0 &&
        history_height > 0 &&
        viewport_width > 0 &&
        viewport_height > 0 &&
        history_width == viewport_width &&
        history_height == viewport_height;
}
