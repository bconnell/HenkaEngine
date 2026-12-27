#ifndef SANDBOX3D_UV_TRANSFORM_FIELDS_H
#define SANDBOX3D_UV_TRANSFORM_FIELDS_H

#include <henka/authoring_uv.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>

typedef struct sandbox3d_uv_transform_fields
{
    char scale_u[24], scale_v[24], degrees[24];
    char pivot_u[24], pivot_v[24], offset_u[24], offset_v[24];
} sandbox3d_uv_transform_fields;

typedef struct sandbox3d_uv_transform_values
{
    henka_vec2 scale, pivot, offset;
    float radians;
} sandbox3d_uv_transform_values;

static inline bool sandbox3d_uv_atlas_parse_float(const char* text, float* value)
{
    char* end = NULL;
    errno = 0;
    *value = strtof(text, &end);
    return end != text && end && *end == '\0' && errno != ERANGE && isfinite(*value);
}

static inline bool sandbox3d_uv_transform_parse(const sandbox3d_uv_transform_fields* fields,
    sandbox3d_uv_transform_values* out)
{
    sandbox3d_uv_transform_values v;
    float degrees;
    if (!sandbox3d_uv_atlas_parse_float(fields->scale_u, &v.scale.x) ||
        !sandbox3d_uv_atlas_parse_float(fields->scale_v, &v.scale.y) ||
        !sandbox3d_uv_atlas_parse_float(fields->degrees, &degrees) ||
        !sandbox3d_uv_atlas_parse_float(fields->pivot_u, &v.pivot.x) ||
        !sandbox3d_uv_atlas_parse_float(fields->pivot_v, &v.pivot.y) ||
        !sandbox3d_uv_atlas_parse_float(fields->offset_u, &v.offset.x) ||
        !sandbox3d_uv_atlas_parse_float(fields->offset_v, &v.offset.y) ||
        v.scale.x == 0 || v.scale.y == 0) return false;

    const double angle = remainder((double)degrees, 360.0);
    v.radians = (float)(angle * 0.01745329251994329577);
    if (angle != 0 && v.radians == 0) return false;
    if (v.scale.x == 1 && v.scale.y == 1 && v.radians == 0 &&
        v.offset.x == 0 && v.offset.y == 0) return false;
    *out = v;
    return true;
}
#endif
