#ifndef HENKA_SCENE2D_H
#define HENKA_SCENE2D_H

#include <stdbool.h>
#include <stdint.h>
#include <henka/math.h>
#include <henka/result.h>

/* A value view of the canonical transform, not an independently stored
 * component. XY is the world plane, +Y is up and +Z faces the camera. */
typedef struct henka_scene2d_transform
{
    henka_vec2 position;
    float rotation_radians;
    henka_vec2 scale;
    float depth;
} henka_scene2d_transform;

/* Positive scale only; use sprite UV flips for reflected artwork. Reject
 * off-plane rotations/scales instead of projecting them away. */
henka_result henka_scene2d_transform_encode(
    const henka_scene2d_transform* value, henka_transform* out_transform);
henka_result henka_scene2d_transform_decode(
    const henka_transform* transform, henka_scene2d_transform* out_value);

/* Pixel rectangles and pivot coordinates use a top-left origin. A pivot of
 * (0.5,0.5) centers the sprite. The texture dimensions describe the actual
 * source atlas. Set texture_vertically_flipped to match its upload policy. */
typedef struct henka_sprite2d_region
{
    uint32_t texture_width;
    uint32_t texture_height;
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    float pixels_per_unit;
    henka_vec2 pivot;
    bool flip_x;
    bool flip_y;
    bool texture_vertically_flipped;
} henka_sprite2d_region;

typedef struct henka_sprite2d_quad
{
    henka_vec2 position[4];
    henka_vec2 uv[4];
    uint32_t indices[6];
} henka_sprite2d_quad;

/* Builds a CCW quad facing +Z. No allocation or scene mutation. Invalid
 * requests leave the output untouched. UVs are texel edges; filtered atlases
 * require appropriate padding and sampler policy. */
henka_result henka_sprite2d_build_quad(
    const henka_sprite2d_region* region, henka_sprite2d_quad* out_quad);

#endif
