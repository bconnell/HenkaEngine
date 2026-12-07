#include <henka/scene2d.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

static unsigned int checks;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
    fprintf(stderr, "scene2d assertion failed at line %d: %s\n", __LINE__, #condition); \
    return 1; } } while (0)

static int close_float(float left, float right)
{
    return fabsf(left - right) <= 0.00001f;
}

int main(void)
{
    henka_scene2d_transform view = {{3.0f, -4.0f}, 0.0f, {2.0f, 3.0f}, 5.0f};
    henka_scene2d_transform decoded;
    henka_transform canonical;
    henka_transform saved;
    henka_sprite2d_region region = {128U, 64U, 32U, 8U, 16U, 24U, 8.0f,
        {0.5f, 0.5f}, false, false, false};
    henka_sprite2d_quad quad;
    henka_sprite2d_quad saved_quad;
    for (int step = -180; step <= 180; ++step)
    {
        view.rotation_radians = (float)((double)step * 3.14159265358979323846 / 180.0);
        CHECK(henka_scene2d_transform_encode(&view, &canonical) == HENKA_SUCCESS);
        CHECK(canonical.rotation.x == 0.0f && canonical.rotation.y == 0.0f && canonical.scale.z == 1.0f);
        CHECK(henka_scene2d_transform_decode(&canonical, &decoded) == HENKA_SUCCESS);
        CHECK(close_float(sinf(decoded.rotation_radians), sinf(view.rotation_radians)));
        CHECK(close_float(cosf(decoded.rotation_radians), cosf(view.rotation_radians)));
        CHECK(decoded.position.x == view.position.x && decoded.position.y == view.position.y &&
            decoded.scale.x == view.scale.x && decoded.scale.y == view.scale.y && decoded.depth == view.depth);
        canonical.rotation.z = -canonical.rotation.z;
        canonical.rotation.w = -canonical.rotation.w;
        CHECK(henka_scene2d_transform_decode(&canonical, &decoded) == HENKA_SUCCESS);
        CHECK(close_float(sinf(decoded.rotation_radians), sinf(view.rotation_radians)) &&
            close_float(cosf(decoded.rotation_radians), cosf(view.rotation_radians)));
    }
    memcpy(&saved, &canonical, sizeof(saved));
    view.scale.x = 0.0f;
    CHECK(henka_scene2d_transform_encode(&view, &canonical) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved, &canonical, sizeof(saved)) == 0);
    view.scale.x = 1.0f;
    view.position.x = NAN;
    CHECK(henka_scene2d_transform_encode(&view, &canonical) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved, &canonical, sizeof(saved)) == 0);
    canonical.rotation.x = 0.01f;
    CHECK(henka_scene2d_transform_decode(&canonical, &decoded) == HENKA_ERROR_INVALID_ARGUMENT);
    canonical = saved;
    canonical.scale.z = 2.0f;
    CHECK(henka_scene2d_transform_decode(&canonical, &decoded) == HENKA_ERROR_INVALID_ARGUMENT);
    canonical = saved;
    canonical.rotation = (henka_quat){0, 0, 0, 0};
    CHECK(henka_scene2d_transform_decode(&canonical, &decoded) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_scene2d_transform_encode(NULL, &canonical) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_scene2d_transform_decode(NULL, &decoded) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_sprite2d_build_quad(&region, &quad) == HENKA_SUCCESS);
    CHECK(close_float(quad.position[0].x, -1.0f) && close_float(quad.position[0].y, -1.5f));
    CHECK(close_float(quad.position[2].x, 1.0f) && close_float(quad.position[2].y, 1.5f));
    CHECK(close_float(quad.uv[0].x, 0.25f) && close_float(quad.uv[0].y, 0.5f));
    CHECK(close_float(quad.uv[2].x, 0.375f) && close_float(quad.uv[2].y, 0.125f));
    for (unsigned int triangle = 0; triangle < 2; ++triangle)
    {
        henka_vec2 a = quad.position[quad.indices[3U * triangle]];
        henka_vec2 b = quad.position[quad.indices[3U * triangle + 1U]];
        henka_vec2 c = quad.position[quad.indices[3U * triangle + 2U]];
        CHECK((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x) > 0.0f);
    }
    region.pivot = (henka_vec2){0.0f, 1.0f};
    region.flip_x = true;
    region.flip_y = true;
    CHECK(henka_sprite2d_build_quad(&region, &quad) == HENKA_SUCCESS);
    CHECK(quad.position[0].x == 0.0f && quad.position[0].y == 0.0f);
    CHECK(close_float(quad.position[2].x, 2.0f) && close_float(quad.position[2].y, 3.0f));
    CHECK(close_float(quad.uv[0].x, 0.375f) && close_float(quad.uv[0].y, 0.125f));
    region.texture_vertically_flipped = true;
    CHECK(henka_sprite2d_build_quad(&region, &quad) == HENKA_SUCCESS);
    CHECK(close_float(quad.uv[0].y, 0.875f) && close_float(quad.uv[2].y, 0.5f));
    memcpy(&saved_quad, &quad, sizeof(saved_quad));
    region.x = UINT32_MAX;
    CHECK(henka_sprite2d_build_quad(&region, &quad) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved_quad, &quad, sizeof(quad)) == 0);
    region.x = 32U;
    region.width = UINT32_MAX;
    CHECK(henka_sprite2d_build_quad(&region, &quad) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved_quad, &quad, sizeof(quad)) == 0);
    region.width = 16U;
    region.pixels_per_unit = INFINITY;
    CHECK(henka_sprite2d_build_quad(&region, &quad) == HENKA_ERROR_INVALID_ARGUMENT);
    region.pixels_per_unit = 8.0f;
    region.pivot.x = -0.01f;
    CHECK(henka_sprite2d_build_quad(&region, &quad) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved_quad, &quad, sizeof(quad)) == 0);
    CHECK(henka_sprite2d_build_quad(NULL, &quad) == HENKA_ERROR_INVALID_ARGUMENT);
    printf("%u scene2d assertions passed\n", checks);
    return 0;
}
