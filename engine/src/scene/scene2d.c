#include <henka/scene2d.h>

#include <math.h>
#include <stddef.h>

#define HENKA_2D_PI 3.14159265358979323846
#define HENKA_2D_POSITION_LIMIT 1000000.0f
#define HENKA_2D_MIN_SCALE 0.0001f
#define HENKA_2D_MAX_SCALE 10000.0f
#define HENKA_2D_ATLAS_LIMIT UINT32_C(16384)

static bool henka_scene2d_transform_valid(const henka_scene2d_transform* value)
{
    return value != NULL &&
        isfinite(value->position.x) && fabsf(value->position.x) <= HENKA_2D_POSITION_LIMIT &&
        isfinite(value->position.y) && fabsf(value->position.y) <= HENKA_2D_POSITION_LIMIT &&
        isfinite(value->depth) && fabsf(value->depth) <= HENKA_2D_POSITION_LIMIT &&
        isfinite(value->rotation_radians) && fabsf(value->rotation_radians) <= (float)HENKA_2D_PI &&
        isfinite(value->scale.x) && value->scale.x >= HENKA_2D_MIN_SCALE && value->scale.x <= HENKA_2D_MAX_SCALE &&
        isfinite(value->scale.y) && value->scale.y >= HENKA_2D_MIN_SCALE && value->scale.y <= HENKA_2D_MAX_SCALE;
}

henka_result henka_scene2d_transform_encode(
    const henka_scene2d_transform* value, henka_transform* out_transform)
{
    henka_transform candidate;
    double half;
    if (out_transform == NULL || !henka_scene2d_transform_valid(value))
        return HENKA_ERROR_INVALID_ARGUMENT;
    half = (double)value->rotation_radians * 0.5;
    candidate.position = (henka_vec3){value->position.x, value->position.y, value->depth};
    candidate.rotation = (henka_quat){0.0f, 0.0f, (float)sin(half), (float)cos(half)};
    candidate.scale = (henka_vec3){value->scale.x, value->scale.y, 1.0f};
    *out_transform = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_scene2d_transform_decode(
    const henka_transform* transform, henka_scene2d_transform* out_value)
{
    henka_scene2d_transform candidate;
    double norm_squared;
    double angle;
    if (transform == NULL || out_value == NULL ||
        transform->rotation.x != 0.0f || transform->rotation.y != 0.0f ||
        transform->scale.z != 1.0f || !isfinite(transform->rotation.z) ||
        !isfinite(transform->rotation.w))
        return HENKA_ERROR_INVALID_ARGUMENT;
    norm_squared = (double)transform->rotation.z * transform->rotation.z +
        (double)transform->rotation.w * transform->rotation.w;
    if (fabs(norm_squared - 1.0) > 0.00001)
        return HENKA_ERROR_INVALID_ARGUMENT;
    angle = 2.0 * atan2((double)transform->rotation.z, (double)transform->rotation.w);
    if (angle > HENKA_2D_PI)
        angle -= 2.0 * HENKA_2D_PI;
    else if (angle < -HENKA_2D_PI)
        angle += 2.0 * HENKA_2D_PI;
    candidate = (henka_scene2d_transform){
        {transform->position.x, transform->position.y}, (float)angle,
        {transform->scale.x, transform->scale.y}, transform->position.z};
    if (!henka_scene2d_transform_valid(&candidate))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_value = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_sprite2d_build_quad(
    const henka_sprite2d_region* region, henka_sprite2d_quad* out_quad)
{
    henka_sprite2d_quad candidate;
    float width, height, left, right, top, bottom, u0, u1, v0, v1;
    if (region == NULL || out_quad == NULL || region->texture_width == 0U ||
        region->texture_height == 0U || region->texture_width > HENKA_2D_ATLAS_LIMIT ||
        region->texture_height > HENKA_2D_ATLAS_LIMIT || region->width == 0U ||
        region->height == 0U || region->x >= region->texture_width ||
        region->y >= region->texture_height || region->width > region->texture_width - region->x ||
        region->height > region->texture_height - region->y ||
        !isfinite(region->pixels_per_unit) || region->pixels_per_unit < 0.0625f ||
        region->pixels_per_unit > 4096.0f || !isfinite(region->pivot.x) ||
        !isfinite(region->pivot.y) || region->pivot.x < 0.0f || region->pivot.x > 1.0f ||
        region->pivot.y < 0.0f || region->pivot.y > 1.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    width = (float)region->width / region->pixels_per_unit;
    height = (float)region->height / region->pixels_per_unit;
    left = -region->pivot.x * width;
    right = (1.0f - region->pivot.x) * width;
    top = region->pivot.y * height;
    bottom = -(1.0f - region->pivot.y) * height;
    u0 = (float)region->x / (float)region->texture_width;
    u1 = (float)(region->x + region->width) / (float)region->texture_width;
    v0 = (float)region->y / (float)region->texture_height;
    v1 = (float)(region->y + region->height) / (float)region->texture_height;
    if (region->texture_vertically_flipped)
    {
        v0 = 1.0f - v0;
        v1 = 1.0f - v1;
    }
    if (region->flip_x)
    {
        const float swap = u0;
        u0 = u1;
        u1 = swap;
    }
    if (region->flip_y)
    {
        const float swap = v0;
        v0 = v1;
        v1 = swap;
    }
    candidate = (henka_sprite2d_quad){
        {{left, bottom}, {right, bottom}, {right, top}, {left, top}},
        {{u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}},
        {0U, 1U, 2U, 0U, 2U, 3U}};
    *out_quad = candidate;
    return HENKA_SUCCESS;
}
