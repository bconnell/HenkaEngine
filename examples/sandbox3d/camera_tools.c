#include "camera_tools.h"

#include <float.h>
#include <math.h>
#include <stddef.h>

static bool sandbox3d_camera_bounds_are_valid(
    henka_bounds bounds)
{
    return
        isfinite(bounds.center.x) &&
        isfinite(bounds.center.y) &&
        isfinite(bounds.center.z) &&
        isfinite(bounds.extents.x) &&
        isfinite(bounds.extents.y) &&
        isfinite(bounds.extents.z) &&
        bounds.extents.x >= 0.0f &&
        bounds.extents.y >= 0.0f &&
        bounds.extents.z >= 0.0f;
}

static bool sandbox3d_camera_entity_is_automatic_content(
    const henka_scene* scene,
    henka_entity entity)
{
    if (scene == NULL ||
        entity == HENKA_INVALID_ENTITY ||
        !henka_scene_is_entity_valid(scene, entity) ||
        !henka_scene_is_entity_visible(scene, entity) ||
        henka_scene_is_entity_helper(scene, entity) ||
        henka_scene_is_entity_transform_locked(scene, entity))
    {
        return false;
    }

    return true;
}

static bool sandbox3d_camera_accumulate_bounds(
    henka_bounds bounds,
    bool* in_out_has_bounds,
    double minimum[3],
    double maximum[3])
{
    double candidate_minimum[3];
    double candidate_maximum[3];
    size_t axis;

    if (in_out_has_bounds == NULL ||
        minimum == NULL ||
        maximum == NULL ||
        !sandbox3d_camera_bounds_are_valid(bounds))
    {
        return false;
    }

    candidate_minimum[0] =
        (double)bounds.center.x - (double)bounds.extents.x;
    candidate_minimum[1] =
        (double)bounds.center.y - (double)bounds.extents.y;
    candidate_minimum[2] =
        (double)bounds.center.z - (double)bounds.extents.z;

    candidate_maximum[0] =
        (double)bounds.center.x + (double)bounds.extents.x;
    candidate_maximum[1] =
        (double)bounds.center.y + (double)bounds.extents.y;
    candidate_maximum[2] =
        (double)bounds.center.z + (double)bounds.extents.z;

    for (axis = 0U; axis < 3U; ++axis)
    {
        if (!isfinite(candidate_minimum[axis]) ||
            !isfinite(candidate_maximum[axis]) ||
            candidate_minimum[axis] > candidate_maximum[axis])
        {
            return false;
        }
    }

    if (!*in_out_has_bounds)
    {
        for (axis = 0U; axis < 3U; ++axis)
        {
            minimum[axis] = candidate_minimum[axis];
            maximum[axis] = candidate_maximum[axis];
        }

        *in_out_has_bounds = true;
        return true;
    }

    for (axis = 0U; axis < 3U; ++axis)
    {
        if (candidate_minimum[axis] < minimum[axis])
        {
            minimum[axis] = candidate_minimum[axis];
        }

        if (candidate_maximum[axis] > maximum[axis])
        {
            maximum[axis] = candidate_maximum[axis];
        }
    }

    return true;
}

static bool sandbox3d_camera_finish_bounds(
    const double minimum[3],
    const double maximum[3],
    henka_bounds* out_bounds)
{
    double center[3];
    double extents[3];
    size_t axis;

    if (minimum == NULL ||
        maximum == NULL ||
        out_bounds == NULL)
    {
        return false;
    }

    for (axis = 0U; axis < 3U; ++axis)
    {
        center[axis] =
            minimum[axis] +
            (maximum[axis] - minimum[axis]) * 0.5;

        extents[axis] =
            (maximum[axis] - minimum[axis]) * 0.5;

        if (!isfinite(center[axis]) ||
            !isfinite(extents[axis]) ||
            fabs(center[axis]) > (double)FLT_MAX ||
            extents[axis] > (double)FLT_MAX ||
            extents[axis] < 0.0)
        {
            return false;
        }
    }

    out_bounds->center =
        (henka_vec3){
            (float)center[0],
            (float)center[1],
            (float)center[2]};

    out_bounds->extents =
        (henka_vec3){
            (float)extents[0],
            (float)extents[1],
            (float)extents[2]};

    return sandbox3d_camera_bounds_are_valid(*out_bounds);
}

bool sandbox3d_camera_resolve_focus_bounds(
    const henka_scene* scene,
    henka_entity preferred_entity,
    const henka_bounds* preferred_bounds,
    henka_bounds* out_bounds)
{
    bool has_bounds;
    double minimum[3];
    double maximum[3];
    size_t entity_count;
    size_t index;

    if (scene == NULL || out_bounds == NULL)
    {
        return false;
    }

    *out_bounds =
        (henka_bounds){
            {0.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, 0.0f}};

    if (preferred_bounds != NULL &&
        sandbox3d_camera_entity_is_automatic_content(
            scene,
            preferred_entity) &&
        sandbox3d_camera_bounds_are_valid(*preferred_bounds))
    {
        *out_bounds = *preferred_bounds;
        return true;
    }

    has_bounds = false;
    minimum[0] = 0.0;
    minimum[1] = 0.0;
    minimum[2] = 0.0;
    maximum[0] = 0.0;
    maximum[1] = 0.0;
    maximum[2] = 0.0;

    entity_count = henka_scene_get_entity_count(scene);

    for (index = 0U; index < entity_count; ++index)
    {
        henka_bounds bounds;
        const henka_entity entity =
            henka_scene_get_entity_at_index(scene, index);

        if (!sandbox3d_camera_entity_is_automatic_content(
                scene,
                entity))
        {
            continue;
        }

        if (henka_scene_get_entity_world_bounds(
                scene,
                entity,
                &bounds) != HENKA_SUCCESS)
        {
            continue;
        }

        (void)sandbox3d_camera_accumulate_bounds(
            bounds,
            &has_bounds,
            minimum,
            maximum);
    }

    if (!has_bounds)
    {
        return false;
    }

    return sandbox3d_camera_finish_bounds(
        minimum,
        maximum,
        out_bounds);
}

bool sandbox3d_camera_apply_framed_preset(
    henka_camera* camera,
    henka_camera_preset preset,
    henka_bounds bounds)
{
    henka_camera candidate;

    if (camera == NULL ||
        !henka_camera_is_valid(camera) ||
        !sandbox3d_camera_bounds_are_valid(bounds))
    {
        return false;
    }

    candidate = *camera;

    if (henka_camera_apply_preset(
            &candidate,
            preset,
            bounds.center) != HENKA_SUCCESS)
    {
        return false;
    }

    if (!henka_camera_frame_bounds(
            &candidate,
            bounds,
            candidate.yaw_radians,
            candidate.pitch_radians))
    {
        return false;
    }

    if (!henka_camera_is_valid(&candidate))
    {
        return false;
    }

    *camera = candidate;
    return true;
}

/* Integrate the zoom distance over logical wheel steps, rather than applying
 * a linear approximation once per frame. Keep the established 12% far-field
 * and 0.25-unit near-field notch sizes, including continuous transitions
 * across their crossover. This makes same-direction fractional gestures
 * independent of frame/event partitioning below the existing burst bound. */
static double sandbox3d_camera_zoom_perspective_distance(
    double distance, double direction_scale)
{
    const double minimum_distance = 0.5;
    const double near_step = 0.25;
    const double crossover = near_step / 0.12;
    const bool zoom_in = direction_scale < 0.0;
    const double log_factor = log(zoom_in ? 0.88 : 1.12);
    double steps = fabs(direction_scale);

    /* Start from the admissible minimum so a camera already inside the
     * dolly boundary does not jump by a frame-dependent amount on zoom out. */
    distance = fmax(minimum_distance, distance);

    if (zoom_in && distance > crossover)
    {
        const double steps_to_crossover = log(crossover / distance) / log_factor;
        if (steps <= steps_to_crossover)
            return distance * exp(log_factor * steps);
        distance = crossover;
        steps -= steps_to_crossover;
    }
    else if (!zoom_in && distance < crossover)
    {
        const double steps_to_crossover = (crossover - distance) / near_step;
        if (steps <= steps_to_crossover)
            return fmax(minimum_distance, distance + near_step * steps);
        distance = crossover;
        steps -= steps_to_crossover;
    }

    if (zoom_in)
        return fmax(minimum_distance, distance - near_step * steps);
    return distance * exp(log_factor * steps);
}

bool sandbox3d_camera_apply_zoom_delta(
    henka_camera* camera,
    henka_vec3 target,
    float direction_scale)
{
    const float maximum_direction_scale = 8.0f;
    henka_camera candidate;
    float bounded_direction_scale;

    if (camera == NULL ||
        !henka_camera_is_valid(camera) ||
        !isfinite(target.x) ||
        !isfinite(target.y) ||
        !isfinite(target.z) ||
        !isfinite(direction_scale) ||
        direction_scale == 0.0f)
    {
        return false;
    }

    bounded_direction_scale = fmaxf(
        -maximum_direction_scale,
        fminf(maximum_direction_scale, direction_scale));
    candidate = *camera;

    if (candidate.projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC)
    {
        const float zoom_factor = bounded_direction_scale < 0.0f
            ? powf(0.88f, -bounded_direction_scale)
            : powf(1.14f, bounded_direction_scale);

        if (!isfinite(zoom_factor) ||
            henka_camera_zoom_orthographic(
                &candidate,
                zoom_factor,
                0.5f,
                80.0f) != HENKA_SUCCESS)
        {
            return false;
        }
    }
    else if (candidate.projection_mode == HENKA_CAMERA_PROJECTION_PERSPECTIVE)
    {
        const float distance = henka_vec3_length(
            henka_vec3_subtract(target, candidate.position));
        if (!isfinite(distance))
            return false;
        const double starting_distance = distance <= 0.0001f ? 0.5 : (double)distance;
        const double next_distance = sandbox3d_camera_zoom_perspective_distance(
            (double)distance, (double)bounded_direction_scale);
        const double step = next_distance - starting_distance;

        if (!isfinite(step) ||
            fabs(step) > (double)FLT_MAX ||
            !henka_camera_dolly_target(&candidate, target, (float)step, 0.5f))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    if (!henka_camera_is_valid(&candidate))
    {
        return false;
    }

    *camera = candidate;
    return true;
}

bool sandbox3d_camera_update_scroll_focus(bool viewport_focused,
    bool window_focused, bool viewport_available, bool click_pressed,
    bool pointer_in_viewport, bool ui_owns_pointer)
{
    if (!window_focused || !viewport_available)
        return false;
    if (click_pressed)
        return pointer_in_viewport && !ui_owns_pointer;
    return viewport_focused;
}

sandbox3d_scroll_action sandbox3d_camera_resolve_scroll_action(
    sandbox3d_scroll_policy policy, henka_vec2 steps)
{
    if (policy.blocked || policy.ui_owns_pointer ||
        (!policy.pointer_in_viewport && !policy.viewport_focused) ||
        !isfinite(steps.x) || !isfinite(steps.y) ||
        (steps.x == 0.0f && steps.y == 0.0f))
        return SANDBOX3D_SCROLL_ACTION_NONE;

    /* Pinch-emulating Ctrl+wheel always zooms. Explicit modifier/tool
     * actions preserve the established hover and conventional mouse paths. */
    if (policy.ctrl)
        return steps.y != 0.0f ? SANDBOX3D_SCROLL_ACTION_ZOOM : SANDBOX3D_SCROLL_ACTION_NONE;
    if (policy.alt)
        return SANDBOX3D_SCROLL_ACTION_ORBIT;
    if (policy.shift)
        return SANDBOX3D_SCROLL_ACTION_PAN;
    if (policy.orbit_tool)
        return SANDBOX3D_SCROLL_ACTION_ORBIT;
    if (policy.pan_tool)
        return SANDBOX3D_SCROLL_ACTION_PAN;
    if (policy.viewport_focused && !policy.focused_scroll_zoom)
        return SANDBOX3D_SCROLL_ACTION_ORBIT;
    return steps.y != 0.0f ? SANDBOX3D_SCROLL_ACTION_ZOOM : SANDBOX3D_SCROLL_ACTION_NONE;
}

henka_vec3 sandbox3d_camera_navigation_target(const henka_bounds* face_bounds,
    const henka_bounds* selected_bounds, const henka_vec3* remembered_target,
    henka_vec3 default_target)
{
    if (face_bounds != NULL && sandbox3d_camera_bounds_are_valid(*face_bounds))
        return face_bounds->center;
    if (selected_bounds != NULL && sandbox3d_camera_bounds_are_valid(*selected_bounds))
        return selected_bounds->center;
    if (remembered_target != NULL && isfinite(remembered_target->x) &&
        isfinite(remembered_target->y) && isfinite(remembered_target->z))
        return *remembered_target;
    return default_target;
}

bool sandbox3d_camera_apply_scroll_navigation(henka_camera* camera,
    henka_vec3* target, sandbox3d_scroll_navigation mode, henka_vec2 steps,
    float orbit_sensitivity, float viewport_height)
{
    henka_camera candidate;
    henka_vec3 next_target;
    const float logical_pixels_per_step = 48.0f;
    /* Match the existing protective per-frame camera zoom input bound.
     * A finite burst must not cause a discontinuous camera teleport. */
    const float maximum_step = 8.0f;
    if (!henka_camera_is_valid(camera) || target == NULL ||
        !isfinite(target->x) || !isfinite(target->y) || !isfinite(target->z) ||
        !isfinite(steps.x) || !isfinite(steps.y) ||
        (steps.x == 0.0f && steps.y == 0.0f) ||
        !isfinite(orbit_sensitivity) || orbit_sensitivity <= 0.0f ||
        !isfinite(viewport_height) || viewport_height <= 0.0f)
        return false;
    steps.x = fmaxf(-maximum_step, fminf(maximum_step, steps.x));
    steps.y = fmaxf(-maximum_step, fminf(maximum_step, steps.y));
    candidate = *camera;
    next_target = *target;
    if (mode == SANDBOX3D_SCROLL_NAVIGATION_ORBIT)
    {
        if (!henka_camera_orbit_target(&candidate, next_target,
                -steps.x * logical_pixels_per_step * orbit_sensitivity,
                -steps.y * logical_pixels_per_step * orbit_sensitivity))
            return false;
    }
    else if (mode == SANDBOX3D_SCROLL_NAVIGATION_PAN)
    {
        const float distance = henka_vec3_length(henka_vec3_subtract(next_target, candidate.position));
        const float height = candidate.projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC ?
            candidate.orthographic_height :
            2.0f * distance * tanf(candidate.field_of_view_radians * 0.5f);
        const float scale = height * logical_pixels_per_step / viewport_height;
        if (!(scale > 0.0f) || !isfinite(scale) ||
            !henka_camera_pan_target(&candidate, &next_target, -steps.x * scale, steps.y * scale))
            return false;
    }
    else return false;
    if (!henka_camera_is_valid(&candidate)) return false;
    *camera = candidate;
    *target = next_target;
    return true;
}
