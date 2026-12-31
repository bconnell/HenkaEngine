#include <henka/gizmo.h>

#include <float.h>
#include <math.h>
#include <string.h>

#include <henka/math.h>
#include <henka/workspace.h>

static bool henka_gizmo_finite_point(henka_vec2 point)
{
    return isfinite(point.x) && isfinite(point.y);
}

static bool henka_gizmo_model_counts_valid(const henka_gizmo_model* model)
{
    if (model == NULL || !model->valid || model->handle_count > HENKA_GIZMO_MAX_HANDLES)
        return false;
    for (size_t i = 0; i < model->handle_count; ++i)
    {
        const henka_gizmo_handle_model* handle = &model->handles[i];
        if (handle->type == HENKA_GIZMO_HANDLE_ROTATE_RING &&
            handle->point_count > HENKA_GIZMO_RING_SAMPLES)
            return false;
    }
    return true;
}

static henka_vec2 henka_gizmo_vec2_subtract(henka_vec2 left, henka_vec2 right)
{
    return (henka_vec2){left.x - right.x, left.y - right.y};
}

static float henka_gizmo_vec2_length(henka_vec2 value)
{
    return sqrtf(value.x * value.x + value.y * value.y);
}

static float henka_gizmo_vec2_dot(henka_vec2 left, henka_vec2 right)
{
    return left.x * right.x + left.y * right.y;
}

static henka_vec2 henka_gizmo_vec2_normalize(henka_vec2 value)
{
    const float length = henka_gizmo_vec2_length(value);
    if (length <= 0.0001f)
    {
        return (henka_vec2){0.0f, 0.0f};
    }

    return (henka_vec2){value.x / length, value.y / length};
}

static henka_result henka_gizmo_project_handle_point(
    const henka_camera* camera,
    henka_viewport viewport,
    henka_vec3 world_point,
    henka_vec2* out_screen_local)
{
    henka_vec2 projected;

    if (camera == NULL || out_screen_local == NULL || !henka_viewport_is_valid(viewport))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_camera_world_to_screen(camera, viewport.width, viewport.height, world_point, &projected, NULL) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_screen_local = projected;
    return HENKA_SUCCESS;
}

static bool henka_gizmo_project_handle_box(
    const henka_camera* camera,
    henka_viewport viewport,
    henka_vec3 world_center,
    float world_half_size,
    henka_vec2* out_screen_center,
    henka_vec2* out_screen_half_extents)
{
    henka_vec2 center;
    henka_vec2 projected_x;
    henka_vec2 projected_y;
    henka_vec2 projected_z;
    float half_width;
    float half_height;

    if (camera == NULL ||
        out_screen_center == NULL ||
        out_screen_half_extents == NULL ||
        world_half_size <= 0.0f ||
        !henka_viewport_is_valid(viewport))
    {
        return false;
    }

    if (henka_gizmo_project_handle_point(camera, viewport, world_center, &center) != HENKA_SUCCESS ||
        henka_gizmo_project_handle_point(camera, viewport, henka_vec3_add(world_center, (henka_vec3){world_half_size, 0.0f, 0.0f}), &projected_x) != HENKA_SUCCESS ||
        henka_gizmo_project_handle_point(camera, viewport, henka_vec3_add(world_center, (henka_vec3){0.0f, world_half_size, 0.0f}), &projected_y) != HENKA_SUCCESS ||
        henka_gizmo_project_handle_point(camera, viewport, henka_vec3_add(world_center, (henka_vec3){0.0f, 0.0f, world_half_size}), &projected_z) != HENKA_SUCCESS)
    {
        return false;
    }

    half_width = fmaxf(fabsf(projected_x.x - center.x), fmaxf(fabsf(projected_y.x - center.x), fabsf(projected_z.x - center.x)));
    half_height = fmaxf(fabsf(projected_x.y - center.y), fmaxf(fabsf(projected_y.y - center.y), fabsf(projected_z.y - center.y)));
    if (half_width < 8.0f)
    {
        half_width = 8.0f;
    }
    if (half_height < 8.0f)
    {
        half_height = 8.0f;
    }

    *out_screen_center = center;
    *out_screen_half_extents = (henka_vec2){half_width, half_height};
    return true;
}

static void henka_gizmo_append_handle(henka_gizmo_model* model, henka_gizmo_handle_model handle)
{
    if (model == NULL || model->handle_count >= HENKA_GIZMO_MAX_HANDLES)
    {
        return;
    }

    model->handles[model->handle_count++] = handle;
}

static void henka_gizmo_append_overlay_primitive(
    henka_gizmo_overlay_model* overlay,
    henka_gizmo_overlay_primitive primitive)
{
    if (overlay == NULL || overlay->primitive_count >= HENKA_GIZMO_MAX_HANDLES)
    {
        return;
    }

    overlay->primitives[overlay->primitive_count++] = primitive;
}

/* Subtract in double before measuring. Two finite world coordinates
 * can be farther apart than a float can represent. */
static double henka_gizmo_radial_offset(henka_vec3 point, henka_vec3 origin, henka_vec3* unit)
{
    const double x = (double)point.x - origin.x;
    const double y = (double)point.y - origin.y;
    const double z = (double)point.z - origin.z;
    const double radius = sqrt(x * x + y * y + z * z);
    if (unit != NULL && isfinite(radius) && radius > 0.0)
        *unit = (henka_vec3){(float)(x / radius), (float)(y / radius), (float)(z / radius)};
    return radius;
}

/* Directions carry orientation only. The general vector normalizer
 * intentionally leaves very small vectors unchanged. */
static henka_vec3 henka_gizmo_unit_direction(henka_vec3 direction)
{
    henka_vec3 unit = {0};
    henka_gizmo_radial_offset(direction, (henka_vec3){0}, &unit);
    return unit;
}

static henka_result henka_gizmo_build_axis_drag_plane(
    henka_vec3 origin,
    henka_vec3 axis_direction,
    henka_vec3 camera_forward,
    henka_vec3* out_plane_origin,
    henka_vec3* out_plane_normal)
{
    henka_vec3 side;
    henka_vec3 normal;

    if (out_plane_origin == NULL || out_plane_normal == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    axis_direction = henka_gizmo_unit_direction(axis_direction);
    camera_forward = henka_gizmo_unit_direction(camera_forward);
    if (henka_vec3_length(camera_forward) == 0.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    side = henka_vec3_cross(camera_forward, axis_direction);
    if (henka_vec3_length(side) <= 0.0001f)
    {
        side = henka_vec3_cross((henka_vec3){0.0f, 1.0f, 0.0f}, axis_direction);
        if (henka_vec3_length(side) <= 0.0001f)
        {
            side = henka_vec3_cross((henka_vec3){1.0f, 0.0f, 0.0f}, axis_direction);
        }
    }

    normal = henka_vec3_cross(axis_direction, side);
    normal = henka_vec3_normalize(normal);
    if (henka_vec3_length(normal) <= 0.0001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_plane_origin = origin;
    *out_plane_normal = normal;
    return HENKA_SUCCESS;
}

henka_result henka_gizmo_get_axis_direction(henka_gizmo_axis axis, henka_vec3* out_direction)
{
    if (out_direction == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    switch (axis)
    {
        case HENKA_GIZMO_AXIS_X:
            *out_direction = (henka_vec3){1.0f, 0.0f, 0.0f};
            return HENKA_SUCCESS;
        case HENKA_GIZMO_AXIS_Y:
            *out_direction = (henka_vec3){0.0f, 1.0f, 0.0f};
            return HENKA_SUCCESS;
        case HENKA_GIZMO_AXIS_Z:
            *out_direction = (henka_vec3){0.0f, 0.0f, 1.0f};
            return HENKA_SUCCESS;
        default:
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
}

static henka_result henka_gizmo_get_scale_axis_direction(
    henka_gizmo_axis axis,
    henka_quat target_rotation,
    henka_vec3* out_direction)
{
    henka_vec3 local_direction;
    henka_vec3 world_direction;

    if (out_direction == NULL || henka_gizmo_get_axis_direction(axis, &local_direction) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    world_direction = henka_quat_rotate_vec3(target_rotation, local_direction);
    if (!isfinite(world_direction.x) || !isfinite(world_direction.y) || !isfinite(world_direction.z) ||
        henka_vec3_length(world_direction) <= 0.0001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_direction = henka_vec3_normalize(world_direction);
    return HENKA_SUCCESS;
}

const char* henka_gizmo_mode_to_string(henka_gizmo_mode mode)
{
    switch (mode)
    {
        case HENKA_GIZMO_MODE_MOVE:
            return "Move";
        case HENKA_GIZMO_MODE_ROTATE:
            return "Rotate";
        case HENKA_GIZMO_MODE_SCALE:
            return "Scale";
        case HENKA_GIZMO_MODE_SELECT:
        default:
            return "Select";
    }
}

const char* henka_gizmo_axis_to_string(henka_gizmo_axis axis)
{
    switch (axis)
    {
        case HENKA_GIZMO_AXIS_X:
            return "X";
        case HENKA_GIZMO_AXIS_Y:
            return "Y";
        case HENKA_GIZMO_AXIS_Z:
            return "Z";
        case HENKA_GIZMO_AXIS_UNIFORM:
            return "Uniform";
        case HENKA_GIZMO_AXIS_NONE:
        default:
            return "None";
    }
}

static henka_result henka_gizmo_snap_value(float value, float increment, float* out_value)
{
    if (out_value == NULL || !isfinite(value) || !isfinite(increment) || increment <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Preserve half steps toward positive infinity without rounding an
     * already aligned odd integer up when the float spacing reaches one. */
    const double units = (double)value / (double)increment;
    /* Keep the existing float quotient for ordinary decimal grid ties
     * (0.25 / 0.1). Above this point float cannot resolve half steps. */
    const double grid_units = fabs(units) < 1.0 / FLT_EPSILON ? (double)(float)units : units;
    const double snapped = floor(grid_units + 0.5) * (double)increment;
    if (!isfinite(snapped) || fabs(snapped) > FLT_MAX)
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    *out_value = (float)snapped;
    return HENKA_SUCCESS;
}

henka_result henka_gizmo_snap_move(float value, float increment, float* out_value)
{
    return henka_gizmo_snap_value(value, increment, out_value);
}

henka_result henka_gizmo_snap_rotate(float angle_radians, float increment, float* out_angle_radians)
{
    return henka_gizmo_snap_value(angle_radians, increment, out_angle_radians);
}

henka_result henka_gizmo_snap_scale(float value, float increment, float minimum_scale, float* out_value)
{
    if (!isfinite(value) || !isfinite(minimum_scale) || minimum_scale <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    const henka_result result = henka_gizmo_snap_value(fmaxf(value, minimum_scale), increment, out_value);
    if (result == HENKA_SUCCESS && *out_value < minimum_scale)
    {
        *out_value = minimum_scale;
    }
    return result;
}

static bool henka_gizmo_finite_vec3(henka_vec3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static double henka_gizmo_dot(henka_vec3 a, henka_vec3 b)
{
    return (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z;
}

static bool henka_gizmo_valid_ray(henka_ray ray)
{
    return henka_gizmo_finite_vec3(ray.origin) && henka_gizmo_finite_vec3(ray.direction) &&
        henka_gizmo_dot(ray.direction, ray.direction) > 0.0;
}

henka_result henka_gizmo_intersect_ray_plane(
    henka_ray ray,
    henka_vec3 plane_origin,
    henka_vec3 plane_normal,
    henka_vec3* out_point,
    float* out_distance)
{
    if (out_point == NULL || out_distance == NULL || !henka_gizmo_valid_ray(ray) ||
        !henka_gizmo_finite_vec3(plane_origin) || !henka_gizmo_finite_vec3(plane_normal))
        return HENKA_ERROR_INVALID_ARGUMENT;

    /* Test the angle, independent of the scales of both input vectors. */
    const double denominator = henka_gizmo_dot(plane_normal, ray.direction);
    const double magnitude = sqrt(henka_gizmo_dot(plane_normal, plane_normal) *
        henka_gizmo_dot(ray.direction, ray.direction));
    if (fabs(denominator) <= 0.0001 * magnitude)
        return HENKA_ERROR_INVALID_ARGUMENT;

    const double distance = (((double)plane_origin.x - ray.origin.x) * plane_normal.x +
        ((double)plane_origin.y - ray.origin.y) * plane_normal.y +
        ((double)plane_origin.z - ray.origin.z) * plane_normal.z) / denominator;
    if (distance < 0.0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const double x = ray.origin.x + distance * ray.direction.x;
    const double y = ray.origin.y + distance * ray.direction.y;
    const double z = ray.origin.z + distance * ray.direction.z;
    if (distance > FLT_MAX || fabs(x) > FLT_MAX || fabs(y) > FLT_MAX || fabs(z) > FLT_MAX)
        return HENKA_ERROR_NUMERIC_RANGE;

    *out_distance = (float)distance;
    *out_point = (henka_vec3){(float)x, (float)y, (float)z};
    return HENKA_SUCCESS;
}

henka_result henka_gizmo_hit_test_axis(
    henka_vec3 origin,
    henka_ray ray,
    float axis_length,
    float axis_radius,
    henka_gizmo_axis* out_axis,
    float* out_distance)
{
    float best_distance;
    henka_gizmo_axis best_axis;
    henka_gizmo_axis axis;

    if (out_axis == NULL || out_distance == NULL || !henka_gizmo_valid_ray(ray) ||
        !henka_gizmo_finite_vec3(origin) || !isfinite(axis_length) || !isfinite(axis_radius) ||
        axis_length <= 0.0f || axis_radius <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    best_axis = HENKA_GIZMO_AXIS_NONE;
    best_distance = FLT_MAX;
    for (axis = HENKA_GIZMO_AXIS_X; axis <= HENKA_GIZMO_AXIS_Z; ++axis)
    {
        henka_vec3 axis_direction;
        henka_vec3 plane_origin;
        henka_vec3 plane_normal;
        henka_vec3 hit_point;
        float plane_distance;

        if (henka_gizmo_get_axis_direction(axis, &axis_direction) != HENKA_SUCCESS)
        {
            continue;
        }

        if (henka_gizmo_build_axis_drag_plane(origin, axis_direction, ray.direction, &plane_origin, &plane_normal) != HENKA_SUCCESS)
        {
            continue;
        }

        if (henka_gizmo_intersect_ray_plane(ray, plane_origin, plane_normal, &hit_point, &plane_distance) != HENKA_SUCCESS)
        {
            continue;
        }

        const double x = (double)hit_point.x - origin.x;
        const double y = (double)hit_point.y - origin.y;
        const double z = (double)hit_point.z - origin.z;
        const double along = x * axis_direction.x + y * axis_direction.y + z * axis_direction.z;
        if (along < 0.0 || along > axis_length)
            continue;

        const double dx = x - along * axis_direction.x;
        const double dy = y - along * axis_direction.y;
        const double dz = z - along * axis_direction.z;
        if (dx * dx + dy * dy + dz * dz > (double)axis_radius * axis_radius)
            continue;

        if (best_axis == HENKA_GIZMO_AXIS_NONE || plane_distance < best_distance)
        {
            best_distance = plane_distance;
            best_axis = axis;
        }
    }

    if (best_axis == HENKA_GIZMO_AXIS_NONE)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_axis = best_axis;
    *out_distance = best_distance;
    return HENKA_SUCCESS;
}

henka_result henka_gizmo_hit_test_rotation_rings(
    henka_vec3 origin,
    henka_ray ray,
    float ring_radius,
    float ring_thickness,
    henka_gizmo_axis* out_axis,
    float* out_distance)
{
    float best_distance;
    henka_gizmo_axis best_axis;
    henka_gizmo_axis axis;

    if (out_axis == NULL || out_distance == NULL || !henka_gizmo_valid_ray(ray) ||
        !henka_gizmo_finite_vec3(origin) || !isfinite(ring_radius) || !isfinite(ring_thickness) ||
        ring_radius <= 0.0f || ring_thickness <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    best_axis = HENKA_GIZMO_AXIS_NONE;
    best_distance = FLT_MAX;
    for (axis = HENKA_GIZMO_AXIS_X; axis <= HENKA_GIZMO_AXIS_Z; ++axis)
    {
        henka_vec3 axis_direction;
        henka_vec3 hit_point;
        float distance;

        if (henka_gizmo_get_axis_direction(axis, &axis_direction) != HENKA_SUCCESS)
        {
            continue;
        }

        if (henka_gizmo_intersect_ray_plane(ray, origin, axis_direction, &hit_point, &distance) != HENKA_SUCCESS)
        {
            continue;
        }

        const double radial_distance = henka_gizmo_radial_offset(hit_point, origin, NULL);
        const double ring_distance = fabs(radial_distance - ring_radius);
        if (ring_distance > ring_thickness)
        {
            continue;
        }

        if (best_axis == HENKA_GIZMO_AXIS_NONE || distance < best_distance)
        {
            best_distance = distance;
            best_axis = axis;
        }
    }

    if (best_axis == HENKA_GIZMO_AXIS_NONE)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_axis = best_axis;
    *out_distance = best_distance;
    return HENKA_SUCCESS;
}

henka_result henka_gizmo_hit_test_uniform_handle(
    henka_vec3 origin,
    henka_ray ray,
    float radius,
    float* out_distance)
{
    if (out_distance == NULL || !isfinite(radius) || radius <= 0.0f ||
        !henka_gizmo_finite_vec3(origin) || !henka_gizmo_valid_ray(ray))
        return HENKA_ERROR_INVALID_ARGUMENT;

    const double x = (double)origin.x - ray.origin.x;
    const double y = (double)origin.y - ray.origin.y;
    const double z = (double)origin.z - ray.origin.z;
    const henka_vec3 d = ray.direction;
    const double projection = (x * d.x + y * d.y + z * d.z) / henka_gizmo_dot(d, d);
    if (projection < 0.0)
        return HENKA_ERROR_UNKNOWN;

    const double dx = x - projection * d.x;
    const double dy = y - projection * d.y;
    const double dz = z - projection * d.z;
    if (dx * dx + dy * dy + dz * dz > (double)radius * radius)
        return HENKA_ERROR_UNKNOWN;
    if (projection > FLT_MAX)
        return HENKA_ERROR_NUMERIC_RANGE;

    *out_distance = (float)projection;
    return HENKA_SUCCESS;
}

henka_result henka_gizmo_project_axis_delta(
    henka_vec3 origin,
    henka_vec3 axis_direction,
    henka_vec3 camera_forward,
    henka_ray start_ray,
    henka_ray current_ray,
    float* out_delta)
{
    henka_vec3 plane_origin;
    henka_vec3 plane_normal;
    henka_vec3 start_point;
    henka_vec3 current_point;
    float start_distance;
    float current_distance;

    if (out_delta == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_gizmo_build_axis_drag_plane(origin, axis_direction, camera_forward, &plane_origin, &plane_normal) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_result result = henka_gizmo_intersect_ray_plane(
        start_ray, plane_origin, plane_normal, &start_point, &start_distance);
    if (result != HENKA_SUCCESS)
        return result;
    result = henka_gizmo_intersect_ray_plane(
        current_ray, plane_origin, plane_normal, &current_point, &current_distance);
    if (result != HENKA_SUCCESS)
        return result;

    /* Project before narrowing. Perpendicular components may span more
     * than FLT_MAX even when the requested displacement is small. */
    const henka_vec3 axis = henka_gizmo_unit_direction(axis_direction);
    const double delta = ((double)current_point.x - start_point.x) * axis.x +
        ((double)current_point.y - start_point.y) * axis.y +
        ((double)current_point.z - start_point.z) * axis.z;
    if (!isfinite(delta) || fabs(delta) > FLT_MAX)
        return HENKA_ERROR_NUMERIC_RANGE;
    *out_delta = (float)delta;
    return HENKA_SUCCESS;
}

henka_result henka_gizmo_project_rotation_delta(
    henka_vec3 origin,
    henka_vec3 axis_direction,
    henka_ray start_ray,
    henka_ray current_ray,
    float* out_angle_radians)
{
    henka_vec3 start_point;
    henka_vec3 current_point;
    henka_vec3 start_vector;
    henka_vec3 current_vector;
    float start_distance;
    float current_distance;
    float cosine;
    float sine;

    if (out_angle_radians == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    axis_direction = henka_gizmo_unit_direction(axis_direction);
    henka_result result = henka_gizmo_intersect_ray_plane(
        start_ray, origin, axis_direction, &start_point, &start_distance);
    if (result != HENKA_SUCCESS)
        return result;
    result = henka_gizmo_intersect_ray_plane(
        current_ray, origin, axis_direction, &current_point, &current_distance);
    if (result != HENKA_SUCCESS)
        return result;

    if (henka_gizmo_radial_offset(start_point, origin, &start_vector) <= 0.000001 ||
        henka_gizmo_radial_offset(current_point, origin, &current_vector) <= 0.000001)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    cosine = henka_vec3_dot(start_vector, current_vector);
    if (cosine > 1.0f)
    {
        cosine = 1.0f;
    }
    if (cosine < -1.0f)
    {
        cosine = -1.0f;
    }
    sine = henka_vec3_dot(axis_direction, henka_vec3_cross(start_vector, current_vector));
    *out_angle_radians = atan2f(sine, cosine);
    return HENKA_SUCCESS;
}

henka_result henka_gizmo_hit_test_segment_2d(
    henka_vec2 point,
    henka_vec2 start,
    henka_vec2 end,
    float tolerance,
    float* out_distance)
{
    if (out_distance == NULL || !isfinite(tolerance) || tolerance <= 0.0f ||
        !henka_gizmo_finite_point(point) || !henka_gizmo_finite_point(start) ||
        !henka_gizmo_finite_point(end))
        return HENKA_ERROR_INVALID_ARGUMENT;

    /* Use the nearest endpoint outside the segment. The first case also
     * handles coincident endpoints without collapsing short segments. */
    const double dx = (double)end.x - start.x;
    const double dy = (double)end.y - start.y;
    const double ax = (double)point.x - start.x;
    const double ay = (double)point.y - start.y;
    const double bx = (double)point.x - end.x;
    const double by = (double)point.y - end.y;
    double distance;
    if (ax * dx + ay * dy <= 0.0)
        distance = sqrt(ax * ax + ay * ay);
    else if (bx * dx + by * dy >= 0.0)
        distance = sqrt(bx * bx + by * by);
    else
        distance = fabs(ax * dy - ay * dx) / sqrt(dx * dx + dy * dy);

    if (distance > tolerance)
        return HENKA_ERROR_UNKNOWN;

    *out_distance = (float)distance;
    return HENKA_SUCCESS;
}

bool henka_gizmo_hit_test_rect_2d(
    henka_vec2 point,
    henka_vec2 center,
    henka_vec2 half_extents,
    float padding)
{
    if (!henka_gizmo_finite_point(point) || !henka_gizmo_finite_point(center) ||
        !henka_gizmo_finite_point(half_extents) || !isfinite(padding) ||
        half_extents.x < 0.0f || half_extents.y < 0.0f || padding < 0.0f)
    {
        return false;
    }

    return point.x >= center.x - ((double)half_extents.x + padding) &&
        point.x <= center.x + ((double)half_extents.x + padding) &&
        point.y >= center.y - ((double)half_extents.y + padding) &&
        point.y <= center.y + ((double)half_extents.y + padding);
}

henka_result henka_gizmo_hit_test_polyline_2d(
    henka_vec2 point,
    const henka_vec2* points,
    size_t point_count,
    float tolerance,
    float* out_distance)
{
    float best_distance;
    bool found = false;
    size_t index;

    if (points == NULL || out_distance == NULL || point_count < 2U || !isfinite(tolerance) || tolerance <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    best_distance = FLT_MAX;
    for (index = 0U; index + 1U < point_count; ++index)
    {
        float segment_distance;

        const henka_result result = henka_gizmo_hit_test_segment_2d(
            point, points[index], points[index + 1U], tolerance, &segment_distance);
        if (result == HENKA_ERROR_INVALID_ARGUMENT)
            return result;
        if (result == HENKA_SUCCESS && (!found || segment_distance < best_distance))
        {
            best_distance = segment_distance;
            found = true;
        }
    }

    if (!found)
        return HENKA_ERROR_UNKNOWN;

    *out_distance = best_distance;
    return HENKA_SUCCESS;
}

static float henka_gizmo_axis_depth_change(const henka_camera* camera, henka_vec3 pivot, henka_vec3 tip)
{
    if (camera->projection_mode != HENKA_CAMERA_PROJECTION_PERSPECTIVE)
        return 0.0f;
    const henka_vec3 forward = henka_camera_get_forward(camera);
    const double depth = henka_gizmo_dot(henka_vec3_subtract(pivot, camera->position), forward);
    if (depth <= 0.0)
        return 0.0f;
    return (float)(henka_gizmo_dot(henka_vec3_subtract(tip, pivot), forward) / depth);
}

henka_result henka_gizmo_build_model(
    const henka_camera* camera,
    henka_viewport viewport,
    henka_entity target_entity,
    henka_transform target_transform,
    henka_gizmo_mode mode,
    henka_vec2 mouse_framebuffer,
    float gizmo_size,
    henka_gizmo_model* out_model)
{
    henka_gizmo_model model;
    size_t index;

    if (camera == NULL ||
        out_model == NULL ||
        !henka_viewport_is_valid(viewport) ||
        !isfinite(gizmo_size) || gizmo_size <= 0.0f || !henka_gizmo_finite_point(mouse_framebuffer))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(&model, 0, sizeof(model));
    model.mouse_local.x = mouse_framebuffer.x - (float)viewport.x;
    model.mouse_local.y = mouse_framebuffer.y - (float)viewport.y;
    if (henka_gizmo_project_handle_point(camera, viewport, target_transform.position, &model.screen_center) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    model.valid = true;
    model.target_entity = target_entity;
    model.mode = mode;
    model.target_transform = target_transform;
    model.viewport = viewport;
    model.mouse_framebuffer = mouse_framebuffer;
    model.gizmo_size = gizmo_size;

    for (index = 0U; index < 3U; ++index)
    {
        const henka_gizmo_axis axis = (henka_gizmo_axis)(index + 1U);
        henka_vec3 axis_direction;
        henka_vec3 world_end;
        henka_vec2 screen_end;

        if (henka_gizmo_get_axis_direction(axis, &axis_direction) != HENKA_SUCCESS)
        {
            continue;
        }

        world_end = henka_vec3_add(target_transform.position, henka_vec3_scale(axis_direction, model.gizmo_size));
        if (henka_gizmo_project_handle_point(camera, viewport, world_end, &screen_end) != HENKA_SUCCESS)
        {
            continue;
        }

        if (mode == HENKA_GIZMO_MODE_MOVE)
        {
            henka_gizmo_handle_model line_handle;
            henka_gizmo_handle_model box_handle;

            /* A view-aligned shaft has no usable drag direction. Its end
             * box must not take priority over an actionable axis either. */
            const float length = henka_gizmo_vec2_length(
                henka_gizmo_vec2_subtract(screen_end, model.screen_center));
            if (!isfinite(length) || length <= 1.0f)
                continue;

            memset(&line_handle, 0, sizeof(line_handle));
            line_handle.visible = true;
            line_handle.mode = mode;
            line_handle.axis = axis;
            line_handle.type = HENKA_GIZMO_HANDLE_MOVE_AXIS;
            line_handle.world_start = target_transform.position;
            line_handle.world_end = world_end;
            line_handle.axis_depth_change = henka_gizmo_axis_depth_change(camera, target_transform.position, world_end);
            line_handle.screen_start = model.screen_center;
            line_handle.screen_end = screen_end;
            line_handle.hit_tolerance = 10.0f;
            henka_gizmo_append_handle(&model, line_handle);

            memset(&box_handle, 0, sizeof(box_handle));
            box_handle.visible = henka_gizmo_project_handle_box(
                camera,
                viewport,
                world_end,
                model.gizmo_size * 0.08f,
                &box_handle.screen_center,
                &box_handle.screen_half_extents);
            box_handle.mode = mode;
            box_handle.axis = axis;
            box_handle.type = HENKA_GIZMO_HANDLE_MOVE_BOX;
            box_handle.world_center = world_end;
            box_handle.axis_depth_change = line_handle.axis_depth_change;
            /* A box is a complete move handle, even if the accompanying
             * line is hidden by viewport chrome. Keep its drag projection. */
            box_handle.screen_start = model.screen_center;
            box_handle.screen_end = screen_end;
            box_handle.hit_tolerance = 4.0f;
            if (box_handle.visible)
            {
                henka_gizmo_append_handle(&model, box_handle);
            }
        }
        else if (mode == HENKA_GIZMO_MODE_ROTATE)
        {
            henka_gizmo_handle_model ring_handle;
            henka_vec3 basis_a;
            henka_vec3 basis_b;
            size_t point_index;

            memset(&ring_handle, 0, sizeof(ring_handle));
            ring_handle.visible = true;
            ring_handle.mode = mode;
            ring_handle.axis = axis;
            ring_handle.type = HENKA_GIZMO_HANDLE_ROTATE_RING;
            ring_handle.world_center = target_transform.position;
            ring_handle.hit_tolerance = 12.0f;

            switch (axis)
            {
                case HENKA_GIZMO_AXIS_X:
                    basis_a = (henka_vec3){0.0f, 1.0f, 0.0f};
                    basis_b = (henka_vec3){0.0f, 0.0f, 1.0f};
                    break;
                case HENKA_GIZMO_AXIS_Y:
                    basis_a = (henka_vec3){1.0f, 0.0f, 0.0f};
                    basis_b = (henka_vec3){0.0f, 0.0f, 1.0f};
                    break;
                case HENKA_GIZMO_AXIS_Z:
                default:
                    basis_a = (henka_vec3){1.0f, 0.0f, 0.0f};
                    basis_b = (henka_vec3){0.0f, 1.0f, 0.0f};
                    break;
            }

            for (point_index = 0U; point_index < HENKA_GIZMO_RING_SAMPLES; ++point_index)
            {
                const float angle = ((float)point_index / (float)(HENKA_GIZMO_RING_SAMPLES - 1U)) * HENKA_PI * 2.0f;
                const henka_vec3 world_point = henka_vec3_add(
                    target_transform.position,
                    henka_vec3_add(
                        henka_vec3_scale(basis_a, cosf(angle) * model.gizmo_size),
                        henka_vec3_scale(basis_b, sinf(angle) * model.gizmo_size)));

                if (henka_gizmo_project_handle_point(camera, viewport, world_point, &ring_handle.points[point_index]) != HENKA_SUCCESS)
                {
                    ring_handle.visible = false;
                    break;
                }
            }

            if (ring_handle.visible)
            {
                float max_radius = 0.0f;

                ring_handle.point_count = HENKA_GIZMO_RING_SAMPLES;
                for (point_index = 0U; point_index < ring_handle.point_count; ++point_index)
                {
                    const float radius = henka_gizmo_vec2_length(henka_gizmo_vec2_subtract(ring_handle.points[point_index], model.screen_center));
                    if (radius > max_radius)
                    {
                        max_radius = radius;
                    }
                }
                if (max_radius + 18.0f > model.dead_zone_radius)
                {
                    model.dead_zone_radius = max_radius + 18.0f;
                }
                henka_gizmo_append_handle(&model, ring_handle);
            }
        }
    }

    if (mode == HENKA_GIZMO_MODE_SCALE)
    {
        henka_gizmo_handle_model scale_handle;

        memset(&scale_handle, 0, sizeof(scale_handle));
        scale_handle.visible = henka_gizmo_project_handle_box(
            camera,
            viewport,
            target_transform.position,
            model.gizmo_size * 0.12f,
            &scale_handle.screen_center,
            &scale_handle.screen_half_extents);
        scale_handle.mode = mode;
        scale_handle.axis = HENKA_GIZMO_AXIS_UNIFORM;
        scale_handle.type = HENKA_GIZMO_HANDLE_SCALE_UNIFORM;
        scale_handle.world_center = target_transform.position;
        scale_handle.hit_tolerance = 6.0f;
        if (scale_handle.visible)
        {
            henka_gizmo_append_handle(&model, scale_handle);
            model.dead_zone_radius = fmaxf(scale_handle.screen_half_extents.x, scale_handle.screen_half_extents.y) + 18.0f;
        }

        for (index = 0U; index < 3U; ++index)
        {
            const henka_gizmo_axis axis = (henka_gizmo_axis)(HENKA_GIZMO_AXIS_X + index);
            henka_gizmo_handle_model axis_handle;
            henka_vec3 axis_direction;
            henka_vec3 world_end;
            henka_vec2 screen_end;
            henka_vec2 projected_axis;
            henka_vec2 screen_direction;
            float projected_length;

            if (henka_gizmo_get_scale_axis_direction(axis, target_transform.rotation, &axis_direction) != HENKA_SUCCESS)
            {
                continue;
            }
            world_end = henka_vec3_add(
                target_transform.position,
                henka_vec3_scale(axis_direction, model.gizmo_size));
            if (henka_gizmo_project_handle_point(camera, viewport, world_end, &screen_end) != HENKA_SUCCESS)
            {
                continue;
            }

            projected_axis = henka_gizmo_vec2_subtract(screen_end, model.screen_center);
            projected_length = henka_gizmo_vec2_length(projected_axis);
            if (projected_length <= model.dead_zone_radius + 8.0f)
            {
                continue;
            }

            memset(&axis_handle, 0, sizeof(axis_handle));
            screen_direction = henka_gizmo_vec2_normalize(projected_axis);
            axis_handle.visible = true;
            axis_handle.mode = mode;
            axis_handle.axis = axis;
            axis_handle.type = HENKA_GIZMO_HANDLE_SCALE_AXIS;
            axis_handle.world_start = target_transform.position;
            axis_handle.world_end = world_end;
            axis_handle.axis_depth_change = henka_gizmo_axis_depth_change(camera, target_transform.position, world_end);
            axis_handle.screen_start = (henka_vec2){
                model.screen_center.x + screen_direction.x * (model.dead_zone_radius + 4.0f),
                model.screen_center.y + screen_direction.y * (model.dead_zone_radius + 4.0f)};
            axis_handle.screen_end = screen_end;
            axis_handle.hit_tolerance = 9.0f;
            henka_gizmo_append_handle(&model, axis_handle);
        }
    }
    else
    {
        /* Preserve the projected ring extent when applying the minimum. */
        model.dead_zone_radius = fmaxf(model.dead_zone_radius, 22.0f);
        for (index = 0U; index < model.handle_count; ++index)
        {
            const henka_gizmo_handle_model* handle = &model.handles[index];
            if (handle->type == HENKA_GIZMO_HANDLE_MOVE_BOX)
            {
                const float radius = fmaxf(handle->screen_half_extents.x, handle->screen_half_extents.y) + 18.0f;
                if (radius > model.dead_zone_radius)
                {
                    model.dead_zone_radius = radius;
                }
            }
        }
    }

    *out_model = model;
    return HENKA_SUCCESS;
}

static bool henka_gizmo_at_rotation_pivot(const henka_gizmo_model* model)
{
    return model->mode == HENKA_GIZMO_MODE_ROTATE &&
        model->mouse_local.x == model->screen_center.x && model->mouse_local.y == model->screen_center.y;
}

henka_result henka_gizmo_hit_test_model(
    const henka_gizmo_model* model,
    henka_gizmo_handle_hit* out_hit)
{
    float best_distance;
    int best_priority = -1;
    size_t index;

    if (out_hit == NULL || !henka_gizmo_model_counts_valid(model))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(out_hit, 0, sizeof(*out_hit));
    out_hit->axis = HENKA_GIZMO_AXIS_NONE;
    out_hit->type = HENKA_GIZMO_HANDLE_NONE;
    out_hit->distance = FLT_MAX;
    out_hit->in_dead_zone = henka_gizmo_vec2_length(henka_gizmo_vec2_subtract(model->mouse_local, model->screen_center)) <= model->dead_zone_radius;

    /* An edge-on ring may cover the pivot, where no angle exists. */
    if (henka_gizmo_at_rotation_pivot(model))
        return HENKA_SUCCESS;

    best_distance = FLT_MAX;
    for (index = 0U; index < model->handle_count; ++index)
    {
        const henka_gizmo_handle_model* handle = &model->handles[index];
        float hit_distance;
        int priority = 0;

        if (!handle->visible)
        {
            continue;
        }

        switch (handle->type)
        {
            case HENKA_GIZMO_HANDLE_MOVE_BOX:
            case HENKA_GIZMO_HANDLE_SCALE_UNIFORM:
                if (henka_gizmo_hit_test_rect_2d(model->mouse_local, handle->screen_center, handle->screen_half_extents, handle->hit_tolerance))
                {
                    hit_distance = henka_gizmo_vec2_length(henka_gizmo_vec2_subtract(model->mouse_local, handle->screen_center));
                    /* A painted filled handle owns the actual pixels inside
                     * its rectangle, before competing line/ring tolerances. */
                    if (henka_gizmo_hit_test_rect_2d(model->mouse_local,handle->screen_center,
                            handle->screen_half_extents,0.0f))
                        priority = 1;
                }
                else
                {
                    continue;
                }
                break;
            case HENKA_GIZMO_HANDLE_MOVE_AXIS:
            case HENKA_GIZMO_HANDLE_SCALE_AXIS:
                if (henka_gizmo_hit_test_segment_2d(model->mouse_local, handle->screen_start, handle->screen_end, handle->hit_tolerance, &hit_distance) != HENKA_SUCCESS)
                {
                    continue;
                }
                break;
            case HENKA_GIZMO_HANDLE_ROTATE_RING:
                if (henka_gizmo_hit_test_polyline_2d(model->mouse_local, handle->points, handle->point_count, handle->hit_tolerance, &hit_distance) != HENKA_SUCCESS)
                {
                    continue;
                }
                break;
            case HENKA_GIZMO_HANDLE_NONE:
            default:
                continue;
        }

        if (priority > best_priority || (priority == best_priority && hit_distance < best_distance))
        {
            best_priority = priority;
            best_distance = hit_distance;
            out_hit->hit = true;
            out_hit->axis = handle->axis;
            out_hit->type = handle->type;
            out_hit->distance = hit_distance;
        }
    }

    return HENKA_SUCCESS;
}

henka_result henka_gizmo_build_overlay_model(
    const henka_gizmo_model* model,
    henka_gizmo_overlay_model* out_overlay)
{
    size_t index;

    if (out_overlay == NULL || !henka_gizmo_model_counts_valid(model))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(out_overlay, 0, sizeof(*out_overlay));
    out_overlay->valid = true;
    out_overlay->target_entity = model->target_entity;
    out_overlay->mode = model->mode;

    for (index = 0U; index < model->handle_count; ++index)
    {
        const henka_gizmo_handle_model* handle = &model->handles[index];
        henka_gizmo_overlay_primitive primitive;

        if (!handle->visible)
        {
            continue;
        }

        memset(&primitive, 0, sizeof(primitive));
        primitive.visible = true;
        primitive.axis = handle->axis;
        primitive.handle_type = handle->type;

        switch (handle->type)
        {
            case HENKA_GIZMO_HANDLE_MOVE_AXIS:
            case HENKA_GIZMO_HANDLE_SCALE_AXIS:
                primitive.type = HENKA_GIZMO_OVERLAY_PRIMITIVE_LINE;
                primitive.start = handle->screen_start;
                primitive.end = handle->screen_end;
                break;

            case HENKA_GIZMO_HANDLE_MOVE_BOX:
            case HENKA_GIZMO_HANDLE_SCALE_UNIFORM:
                primitive.type = HENKA_GIZMO_OVERLAY_PRIMITIVE_RECT;
                primitive.center = handle->screen_center;
                primitive.half_extents = handle->screen_half_extents;
                break;

            case HENKA_GIZMO_HANDLE_ROTATE_RING:
                primitive.type = HENKA_GIZMO_OVERLAY_PRIMITIVE_POLYLINE;
                primitive.point_count = handle->point_count;
                memcpy(primitive.points, handle->points, primitive.point_count * sizeof(primitive.points[0]));
                break;

            case HENKA_GIZMO_HANDLE_NONE:
            default:
                continue;
        }

        henka_gizmo_append_overlay_primitive(out_overlay, primitive);
    }

    return HENKA_SUCCESS;
}

/* Opposite samples have perspective divisors 1+d and 1-d. Their
 * harmonic mean recovers the projected basis at the pivot, where both
 * axes share the same depth. Orthographic samples already match. */
static henka_vec2 henka_gizmo_ring_basis(
    const henka_gizmo_handle_model* ring, henka_vec2 center, size_t index)
{
    const size_t opposite = index + (HENKA_GIZMO_RING_SAMPLES - 1U) / 2U;
    const henka_vec2 a = henka_gizmo_vec2_subtract(ring->points[index], center);
    const henka_vec2 b = henka_gizmo_vec2_subtract(center, ring->points[opposite]);
    const double la = hypot(a.x, a.y);
    const double lb = hypot(b.x, b.y);
    if (!(la > 0.0 && lb > 0.0))
        return (henka_vec2){0};
    const double scale = 2.0 * lb / (la + lb);
    return (henka_vec2){(float)(a.x * scale), (float)(a.y * scale)};
}

static float henka_gizmo_ring_angle(const henka_gizmo_drag_state* drag, henka_vec2 mouse)
{
    const double x = (double)mouse.x - drag->drag_center_screen.x;
    const double y = (double)mouse.y - drag->drag_center_screen.y;
    if (drag->drag_start_projection == 0.0f)
        return atan2f(mouse.y - drag->drag_center_screen.y, mouse.x - drag->drag_center_screen.x);

    /* In the first basis direction's frame the two columns are (1,0)
     * and (parallel, perpendicular). Undo their shear and foreshortening. */
    const henka_vec2 u = drag->drag_axis_screen_direction;
    const double second = (u.x * y - u.y * x) / drag->drag_start_projection;
    const double first = u.x * x + u.y * y - second * drag->drag_axis_screen_length;
    return (float)atan2(second, first);
}

henka_result henka_gizmo_begin_drag(
    const henka_gizmo_model* model,
    const henka_gizmo_handle_hit* hit,
    henka_gizmo_drag_state* out_drag)
{
    const henka_gizmo_handle_model* selected = NULL;
    henka_vec2 direction = {0};
    float length = 0.0f;
    float projection = 0.0f;

    if (hit == NULL || out_drag == NULL || !hit->hit || !henka_gizmo_model_counts_valid(model) ||
        !henka_gizmo_finite_point(model->mouse_local) || !henka_gizmo_finite_point(model->screen_center))
        return HENKA_ERROR_INVALID_ARGUMENT;

    /* A hit may predate a mode or visibility change. Resolve the exact
     * painted handle before modifying the caller's drag state. */
    for (size_t i = 0; i < model->handle_count; ++i)
    {
        const henka_gizmo_handle_model* handle = &model->handles[i];
        if (handle->visible && handle->type == hit->type && handle->axis == hit->axis &&
            handle->mode == model->mode)
        {
            selected = handle;
            break;
        }
    }
    if (selected == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;

    const bool move = hit->type == HENKA_GIZMO_HANDLE_MOVE_AXIS || hit->type == HENKA_GIZMO_HANDLE_MOVE_BOX;
    const bool scale_axis = hit->type == HENKA_GIZMO_HANDLE_SCALE_AXIS;
    const bool uniform = hit->type == HENKA_GIZMO_HANDLE_SCALE_UNIFORM;
    if (!((move && model->mode == HENKA_GIZMO_MODE_MOVE) ||
          ((scale_axis || uniform) && model->mode == HENKA_GIZMO_MODE_SCALE) ||
          (hit->type == HENKA_GIZMO_HANDLE_ROTATE_RING && model->mode == HENKA_GIZMO_MODE_ROTATE)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (uniform ? hit->axis != HENKA_GIZMO_AXIS_UNIFORM :
        (hit->axis < HENKA_GIZMO_AXIS_X || hit->axis > HENKA_GIZMO_AXIS_Z))
        return HENKA_ERROR_INVALID_ARGUMENT;

    /* A projected ring can cross the pivot when viewed edge on. */
    if (henka_gizmo_at_rotation_pivot(model))
        return HENKA_ERROR_INVALID_ARGUMENT;

    if (move || scale_axis)
    {
        const henka_vec2 axis_delta = henka_gizmo_vec2_subtract(selected->screen_end, selected->screen_start);
        length = henka_gizmo_vec2_length(axis_delta);
        if (!isfinite(length) || length <= 1.0f)
            return HENKA_ERROR_INVALID_ARGUMENT;
        direction = henka_gizmo_vec2_normalize(axis_delta);
        if (!isfinite(selected->axis_depth_change) || selected->axis_depth_change <= -1.0f)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (scale_axis)
        {
            /* The visible shaft omits the center box. Use the entire axis
             * for perspective interpolation, including that hidden span. */
            length = henka_gizmo_vec2_length(henka_gizmo_vec2_subtract(selected->screen_end, model->screen_center));
            if (!isfinite(length) || length <= 1.0f)
                return HENKA_ERROR_INVALID_ARGUMENT;
            projection = henka_gizmo_vec2_dot(
                henka_gizmo_vec2_subtract(model->mouse_local, model->screen_center), direction);
            if (!isfinite(projection) || projection <= 1.0f)
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    memset(out_drag, 0, sizeof(*out_drag));
    out_drag->dragging = true;
    out_drag->target_entity = model->target_entity;
    out_drag->drag_start_mouse_framebuffer = model->mouse_framebuffer;
    out_drag->drag_start_mouse_local = model->mouse_local;
    out_drag->drag_start_viewport = model->viewport;
    out_drag->drag_start_transform = model->target_transform;
    out_drag->active_axis = hit->axis;
    out_drag->active_mode = model->mode;
    out_drag->drag_center_screen = model->screen_center;
    out_drag->gizmo_size = model->gizmo_size;
    out_drag->drag_start_angle = atan2f(
        out_drag->drag_start_mouse_local.y - out_drag->drag_center_screen.y,
        out_drag->drag_start_mouse_local.x - out_drag->drag_center_screen.x);

    if (move || scale_axis)
    {
        out_drag->axis_depth_change = selected->axis_depth_change;
        out_drag->drag_axis_screen_length = length;
        out_drag->drag_axis_screen_direction = direction;
        out_drag->drag_start_projection = projection;
    }
    else if (model->mode == HENKA_GIZMO_MODE_ROTATE &&
        selected->point_count == HENKA_GIZMO_RING_SAMPLES)
    {
        const henka_vec2 a = henka_gizmo_ring_basis(selected, model->screen_center, 0U);
        const henka_vec2 b = henka_gizmo_ring_basis(
            selected, model->screen_center, (HENKA_GIZMO_RING_SAMPLES - 1U) / 4U);
        const double aa = (double)a.x * a.x + (double)a.y * a.y;
        const double bb = (double)b.x * b.x + (double)b.y * b.y;
        const double cross = (double)a.x * b.y - (double)a.y * b.x;
        /* Edge-on rings have no stable inverse. Keep the screen angle. */
        if (fabs(cross) > 0.000001 * (aa + bb))
        {
            /* The Y ring runs from X toward Z, opposite a positive Y turn.
             * Store the second basis in units of the first for rotation. */
            const double sign = hit->axis == HENKA_GIZMO_AXIS_Y ? -1.0 : 1.0;
            const double length_a = sqrt(aa);
            out_drag->drag_axis_screen_direction = (henka_vec2){(float)(a.x / length_a), (float)(a.y / length_a)};
            out_drag->drag_axis_screen_length = (float)(sign * ((double)a.x * b.x + (double)a.y * b.y) / aa);
            out_drag->drag_start_projection = (float)(sign * cross / aa);
            out_drag->drag_start_angle = henka_gizmo_ring_angle(out_drag, model->mouse_local);
        }
    }
    else if (uniform)
    {
        henka_vec2 start_from_center = henka_gizmo_vec2_subtract(out_drag->drag_start_mouse_local, out_drag->drag_center_screen);

        out_drag->drag_axis_screen_direction = henka_gizmo_vec2_normalize(start_from_center);
        if (henka_gizmo_vec2_length(out_drag->drag_axis_screen_direction) <= 0.0001f)
        {
            out_drag->drag_axis_screen_direction = henka_gizmo_vec2_normalize((henka_vec2){1.0f, -1.0f});
        }
        out_drag->drag_start_projection = henka_gizmo_vec2_dot(start_from_center, out_drag->drag_axis_screen_direction);
        if (out_drag->drag_start_projection < 14.0f)
        {
            out_drag->drag_start_projection = 14.0f;
        }
    }

    return HENKA_SUCCESS;
}

static bool henka_gizmo_finite_transform(henka_transform transform)
{
    return henka_gizmo_finite_vec3(transform.position) && henka_gizmo_finite_vec3(transform.scale) &&
        isfinite(transform.rotation.x) && isfinite(transform.rotation.y) &&
        isfinite(transform.rotation.z) && isfinite(transform.rotation.w);
}

/* For screen distance s along a projected axis of length L, the world
 * fraction is s / (L + (L - s) * depth_change). Beyond the vanishing
 * point no forward projection exists. */
static double henka_gizmo_axis_denominator(const henka_gizmo_drag_state* drag, double s)
{
    const double length = drag->drag_axis_screen_length;
    return length + (length - s) * drag->axis_depth_change;
}

henka_result henka_gizmo_apply_drag_to_transform(
    const henka_gizmo_drag_state* drag,
    henka_vec2 current_mouse_local,
    const henka_gizmo_snap_settings* snap_settings,
    henka_transform* out_transform)
{
    henka_transform transform;
    float delta;
    float snapped_value;
    henka_result snap_result;

    if (drag == NULL || out_transform == NULL || !drag->dragging ||
        !isfinite(current_mouse_local.x) || !isfinite(current_mouse_local.y))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    transform = drag->drag_start_transform;
    if (!henka_gizmo_finite_transform(transform))
        return HENKA_ERROR_NUMERIC_RANGE;

    /* A press/release at the visible handle is not a transform. In
     * particular, uniform-scale's minimum reference radius must not turn a
     * zero-motion click into a destructive shrink or snap. */
    if (current_mouse_local.x == drag->drag_start_mouse_local.x &&
        current_mouse_local.y == drag->drag_start_mouse_local.y)
    {
        *out_transform = transform;
        return HENKA_SUCCESS;
    }
    switch (drag->active_mode)
    {
        case HENKA_GIZMO_MODE_MOVE:
        {
            henka_vec3 axis_direction;
            henka_vec2 drag_delta;

            if (henka_gizmo_get_axis_direction(drag->active_axis, &axis_direction) != HENKA_SUCCESS ||
                drag->drag_axis_screen_length <= 1.0f)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }

            drag_delta = henka_gizmo_vec2_subtract(current_mouse_local, drag->drag_start_mouse_local);
            delta = henka_gizmo_vec2_dot(drag_delta, drag->drag_axis_screen_direction);
            /* Orthogonal travel leaves the constrained coordinate unchanged.
             * Do not drag an off-grid origin onto the grid in that case. */
            if (delta == 0.0f) break;
            if (drag->axis_depth_change != 0.0f)
            {
                const double start = henka_gizmo_vec2_dot(henka_gizmo_vec2_subtract(
                    drag->drag_start_mouse_local, drag->drag_center_screen), drag->drag_axis_screen_direction);
                const double a = henka_gizmo_axis_denominator(drag, start);
                const double b = henka_gizmo_axis_denominator(drag, start + delta);
                if (!(a > 0.0 && b > 0.0))
                    return HENKA_ERROR_INVALID_ARGUMENT;
                /* Difference of the two world fractions without cancellation. */
                const double travel = (double)delta * drag->gizmo_size * drag->drag_axis_screen_length *
                    (1.0 + drag->axis_depth_change) / (a * b);
                if (!isfinite(travel) || fabs(travel) > FLT_MAX)
                    return HENKA_ERROR_NUMERIC_RANGE;
                delta = (float)travel;
            }
            else
            {
                delta *= drag->gizmo_size / drag->drag_axis_screen_length;
            }
            transform.position = henka_vec3_add(drag->drag_start_transform.position, henka_vec3_scale(axis_direction, delta));
            if (snap_settings != NULL && snap_settings->enabled)
            {
                if (drag->active_axis == HENKA_GIZMO_AXIS_X)
                {
                    snap_result = henka_gizmo_snap_move(
                        transform.position.x,
                        snap_settings->move_snap_increment,
                        &transform.position.x);
                }
                else if (drag->active_axis == HENKA_GIZMO_AXIS_Y)
                {
                    snap_result = henka_gizmo_snap_move(
                        transform.position.y,
                        snap_settings->move_snap_increment,
                        &transform.position.y);
                }
                else if (drag->active_axis == HENKA_GIZMO_AXIS_Z)
                {
                    snap_result = henka_gizmo_snap_move(
                        transform.position.z,
                        snap_settings->move_snap_increment,
                        &transform.position.z);
                }
                else
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }

                if (snap_result != HENKA_SUCCESS)
                {
                    return snap_result;
                }
            }
            break;
        }

        case HENKA_GIZMO_MODE_ROTATE:
        {
            henka_vec3 axis_direction;
            float current_angle;

            if (henka_gizmo_get_axis_direction(drag->active_axis, &axis_direction) != HENKA_SUCCESS)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }

            if (!isfinite(drag->drag_start_angle) || fabsf(drag->drag_start_angle) > HENKA_PI ||
                !henka_gizmo_finite_point(drag->drag_center_screen) ||
                (current_mouse_local.x == drag->drag_center_screen.x &&
                 current_mouse_local.y == drag->drag_center_screen.y))
                return HENKA_ERROR_INVALID_ARGUMENT;

            current_angle = henka_gizmo_ring_angle(drag, current_mouse_local);
            if (!isfinite(current_angle))
                return HENKA_ERROR_INVALID_ARGUMENT;
            delta = current_angle - drag->drag_start_angle;
            if (delta > HENKA_PI)
            {
                delta -= HENKA_PI * 2.0f;
            }
            else if (delta < -HENKA_PI)
            {
                delta += HENKA_PI * 2.0f;
            }
            if (snap_settings != NULL && snap_settings->enabled)
            {
                snap_result = henka_gizmo_snap_rotate(delta, snap_settings->rotate_snap_increment, &delta);
                if (snap_result != HENKA_SUCCESS)
                {
                    return snap_result;
                }
            }
            /* Radial travel and sub-step snaps must preserve the authored
             * quaternion exactly. Even an identity multiply normalizes it. */
            if (delta == 0.0f)
                break;
            transform.rotation = henka_quat_multiply(henka_quat_from_axis_angle(axis_direction, delta), transform.rotation);
            break;
        }

        case HENKA_GIZMO_MODE_SCALE:
        {
            henka_vec2 current_from_center;
            float* affected_scale;
            float original_axis_scale;
            float current_projection;
            float scale_factor;
            float minimum_scale;

            affected_scale = NULL;
            original_axis_scale = 1.0f;
            switch (drag->active_axis)
            {
                case HENKA_GIZMO_AXIS_X:
                    affected_scale = &transform.scale.x;
                    original_axis_scale = drag->drag_start_transform.scale.x;
                    break;
                case HENKA_GIZMO_AXIS_Y:
                    affected_scale = &transform.scale.y;
                    original_axis_scale = drag->drag_start_transform.scale.y;
                    break;
                case HENKA_GIZMO_AXIS_Z:
                    affected_scale = &transform.scale.z;
                    original_axis_scale = drag->drag_start_transform.scale.z;
                    break;
                case HENKA_GIZMO_AXIS_UNIFORM:
                    break;
                case HENKA_GIZMO_AXIS_NONE:
                default:
                    return HENKA_ERROR_INVALID_ARGUMENT;
            }

            if (!isfinite(drag->drag_start_projection) || fabsf(drag->drag_start_projection) <= 0.001f ||
                !isfinite(drag->drag_axis_screen_direction.x) ||
                !isfinite(drag->drag_axis_screen_direction.y))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            current_from_center = henka_gizmo_vec2_subtract(current_mouse_local, drag->drag_center_screen);
            current_projection = henka_gizmo_vec2_dot(current_from_center, drag->drag_axis_screen_direction);
            /* Uniform scale may begin at the very center. Its reference
             * radius is deliberately bounded for stable sensitivity; measure
             * displacement from the actual press, rather than treating
             * that artificial radius as the original pointer position. */
            if (affected_scale == NULL)
            {
                float change = henka_gizmo_vec2_dot(
                    henka_gizmo_vec2_subtract(current_mouse_local, drag->drag_start_mouse_local),
                    drag->drag_axis_screen_direction) / drag->drag_start_projection;
                if (!isfinite(change))
                    return HENKA_ERROR_INVALID_ARGUMENT;
                /* Anchor uniform steps at the original size. Snapping the
                 * multiplier itself can shrink an outward drag when the
                 * increment does not divide one evenly. */
                if (change != 0.0f && snap_settings != NULL && snap_settings->enabled)
                {
                    snap_result = henka_gizmo_snap_value(change, snap_settings->scale_snap_increment, &change);
                    if (snap_result != HENKA_SUCCESS)
                        return snap_result;
                }
                scale_factor = 1.0f + change;
            }
            else
            {
                if (drag->axis_depth_change != 0.0f)
                {
                    const double a = henka_gizmo_axis_denominator(drag, drag->drag_start_projection);
                    const double b = henka_gizmo_axis_denominator(drag, current_projection);
                    if (!(a > 0.0 && b > 0.0))
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    const double factor = current_projection * a / (drag->drag_start_projection * b);
                    if (!isfinite(factor) || fabs(factor) > FLT_MAX)
                        return HENKA_ERROR_NUMERIC_RANGE;
                    scale_factor = (float)factor;
                }
                else
                {
                    scale_factor = current_projection / drag->drag_start_projection;
                }
            }
            if (!isfinite(scale_factor))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            /* A unit factor must preserve small and mirrored axes even if
             * their current values are below the interactive snap floor. */
            if (scale_factor == 1.0f) break;
            if (scale_factor < 0.05f)
            {
                scale_factor = 0.05f;
            }

            if (affected_scale == NULL)
            {
                transform.scale = henka_vec3_scale(drag->drag_start_transform.scale, scale_factor);
                break;
            }

            *affected_scale = original_axis_scale * scale_factor;
            minimum_scale = (snap_settings != NULL && isfinite(snap_settings->minimum_scale) &&
                snap_settings->minimum_scale > 0.0f) ? snap_settings->minimum_scale : 0.01f;
            if (snap_settings != NULL && snap_settings->enabled)
            {
                const float scale_sign = signbit(original_axis_scale) ? -1.0f : 1.0f;
                snap_result = henka_gizmo_snap_scale(
                    fabsf(*affected_scale), snap_settings->scale_snap_increment, minimum_scale, &snapped_value);
                if (snap_result != HENKA_SUCCESS)
                    return snap_result;
                *affected_scale = scale_sign * snapped_value;
            }
            else if (fabsf(*affected_scale) < minimum_scale)
            {
                *affected_scale = signbit(original_axis_scale) ? -minimum_scale : minimum_scale;
            }
            break;
        }

        case HENKA_GIZMO_MODE_SELECT:
        default:
            return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!henka_gizmo_finite_transform(transform))
        return HENKA_ERROR_NUMERIC_RANGE;
    *out_transform = transform;
    return HENKA_SUCCESS;
}
