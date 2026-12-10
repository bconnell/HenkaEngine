#include <henka/celestial_clock.h>
#include "../engine/src/scene/scene_internal.h"

#include <math.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"celestial clock line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
#define OK(x) CHECK((x) == HENKA_SUCCESS)

static bool same_direction(henka_vec3 a, henka_vec3 b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

int main(void)
{
    henka_scene* scene = NULL;
    int result = 1;
    henka_celestial_clock clock = {2460390.0, 0, 0, 3, 0.2f, 0};
    henka_celestial_sample day, night, replay;
    henka_scene_environment_desc env = henka_scene_environment_default(), after;
    OK(henka_celestial_clock_sample(&clock, 0, &day));
    OK(henka_celestial_clock_sample(&clock, 43200, &night));
    CHECK(day.sun_intensity > 2.99f && night.sun_intensity == 0);
    CHECK(day.moon_intensity >= 0 && day.moon_intensity <= clock.full_moon_intensity);
    CHECK(henka_celestial_clock_sample(&clock, INT64_MAX, &night) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(night.sun_intensity == 0);
    CHECK(henka_celestial_clock_sample(&clock, 0, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    OK(henka_scene_create(&scene));
    CHECK(henka_celestial_clock_seek(scene, &clock, 3600) == HENKA_ERROR_INVALID_STATE);
    CHECK(clock.offset_seconds == 0);
    env.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    env.time_of_day_enabled = true;
    env.time_of_day_hours = 7.5f;
    env.clouds.enabled = false;
    env.aerial_perspective_density = 0.003f;
    env.stars.rotation = 1.25f;
    OK(henka_scene_set_environment(scene, env));
    const uint64_t revision = henka_scene_get_render_revision(scene);
    OK(henka_celestial_clock_seek(scene, &clock, 0));
    CHECK(henka_scene_get_render_revision(scene) == revision + 1U);
    OK(henka_scene_get_environment(scene, &after));
    CHECK(!after.time_of_day_enabled && after.time_of_day_hours == 7.5f);
    CHECK(after.sun.manual_direction && after.moon.manual_direction);
    CHECK(same_direction(after.sun.direction, day.sun.direction));
    CHECK(same_direction(after.moon.direction, day.moon.direction));
    CHECK(after.sun.angular_radius == day.sun.angular_radius && after.moon.angular_radius == day.moon.angular_radius);
    CHECK(after.moon.intensity == clock.full_moon_intensity &&
        after.moon_dark_fraction == 1.0f - day.moon.illuminated_fraction);
    CHECK(after.sun.enabled == env.sun.enabled && after.moon.enabled == env.moon.enabled);
    CHECK(same_direction(after.sun.color, env.sun.color) && same_direction(after.moon.color, env.moon.color));
    CHECK(after.aerial_perspective_density == env.aerial_perspective_density && after.stars.rotation == env.stars.rotation);
    OK(henka_celestial_clock_advance(scene, &clock, 43200));
    CHECK(clock.offset_seconds == 43200);
    OK(henka_scene_get_environment(scene, &after));
    CHECK(after.sun.intensity == 0 && same_direction(after.moon.direction, night.moon.direction));
    CHECK(henka_celestial_clock_advance(scene, &clock, INT64_MAX) == HENKA_ERROR_NUMERIC_RANGE);
    CHECK(henka_celestial_clock_advance(scene, &clock, INT64_MIN) == HENKA_ERROR_NUMERIC_RANGE);
    CHECK(clock.offset_seconds == 43200);
    OK(henka_celestial_clock_advance(scene, &clock, -43200));
    OK(henka_celestial_clock_sample(&clock, clock.offset_seconds, &replay));
    CHECK(same_direction(day.sun.direction, replay.sun.direction) && same_direction(day.moon.direction, replay.moon.direction));
    OK(henka_scene_get_environment(scene, &after));
    CHECK(after.sun.intensity == day.sun_intensity);
    clock.latitude_degrees = NAN;
    const uint64_t before_invalid = henka_scene_get_render_revision(scene);
    CHECK(henka_celestial_clock_seek(scene, &clock, 3600) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(clock.offset_seconds == 0 && henka_scene_get_render_revision(scene) == before_invalid);
    clock.latitude_degrees = 0;
    for (int i = 0; i < 1000; ++i)
    {
        const int64_t offset = (int64_t)i * 3600;
        OK(henka_celestial_clock_seek(scene, &clock, offset));
        OK(henka_celestial_clock_sample(&clock, offset, &replay));
        OK(henka_scene_get_environment(scene, &after));
        CHECK(same_direction(after.sun.direction, replay.sun.direction));
        CHECK(same_direction(after.moon.direction, replay.moon.direction));
        CHECK(clock.offset_seconds == offset);
    }
    const int64_t last_offset = clock.offset_seconds;
    const henka_scene_environment_desc prior = after;
    const uint64_t last_revision = scene->render_revision;
    scene->render_revision = UINT64_MAX;
    CHECK(henka_celestial_clock_advance(scene, &clock, 3600) == HENKA_ERROR_LIMIT);
    CHECK(clock.offset_seconds == last_offset);
    OK(henka_scene_get_environment(scene, &after));
    CHECK(same_direction(after.sun.direction, prior.sun.direction));
    CHECK(same_direction(after.moon.direction, prior.moon.direction));
    scene->render_revision = last_revision;
    puts("celestial clock: deterministic sampling, 1000 projections, boundary and preservation checks passed");
    result = 0;
cleanup:
    if (scene != NULL) henka_scene_destroy(scene);
    return result;
}
