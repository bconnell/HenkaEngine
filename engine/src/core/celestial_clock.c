#include <henka/celestial_clock.h>

#include <math.h>

#define CELESTIAL_MAX_OFFSET INT64_C(6311520000)

henka_result henka_celestial_clock_sample(const henka_celestial_clock* clock,
    int64_t offset_seconds, henka_celestial_sample* out)
{
    if (clock == NULL || out == NULL || !isfinite(clock->epoch_julian_date) ||
        fabs(clock->epoch_julian_date - 2451545.0) > 36525.0 ||
        offset_seconds < -CELESTIAL_MAX_OFFSET || offset_seconds > CELESTIAL_MAX_OFFSET ||
        !isfinite(clock->peak_sun_intensity) || clock->peak_sun_intensity < 0.0f ||
        clock->peak_sun_intensity > 64.0f || !isfinite(clock->full_moon_intensity) ||
        clock->full_moon_intensity < 0.0f || clock->full_moon_intensity > 16.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;

    const double jd = clock->epoch_julian_date + (double)offset_seconds / 86400.0;
    henka_celestial_sample candidate;
    henka_result result = henka_solar_position_evaluate(jd, clock->latitude_degrees,
        clock->longitude_degrees, &candidate.sun);
    if (result != HENKA_SUCCESS)
        return result;
    result = henka_lunar_position_evaluate(jd, clock->latitude_degrees,
        clock->longitude_degrees, &candidate.moon);
    if (result != HENKA_SUCCESS)
        return result;
    candidate.sun_intensity = clock->peak_sun_intensity * fmaxf(0.0f, -candidate.sun.direction.y);
    candidate.moon_intensity = clock->full_moon_intensity * candidate.moon.illuminated_fraction;
    *out = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_celestial_clock_seek(henka_scene* scene,
    henka_celestial_clock* clock, int64_t offset_seconds)
{
    if (scene == NULL || clock == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_celestial_sample sample;
    henka_result result = henka_celestial_clock_sample(clock, offset_seconds, &sample);
    if (result != HENKA_SUCCESS)
        return result;
    henka_scene_environment_desc environment;
    result = henka_scene_get_environment(scene, &environment);
    if (result != HENKA_SUCCESS)
        return result;
    if (environment.mode != HENKA_SCENE_ENVIRONMENT_PROCEDURAL)
        return HENKA_ERROR_INVALID_STATE;

    environment.time_of_day_enabled = false;
    environment.sun.manual_direction = true;
    environment.sun.direction = sample.sun.direction;
    environment.sun.angular_radius = sample.sun.angular_radius;
    environment.sun.intensity = sample.sun_intensity;
    environment.moon.manual_direction = true;
    environment.moon.direction = sample.moon.direction;
    environment.moon.angular_radius = sample.moon.angular_radius;
    environment.moon.intensity = clock->full_moon_intensity;
    environment.moon_dark_fraction = 1.0f - sample.moon.illuminated_fraction;
    result = henka_scene_set_environment(scene, environment);
    if (result == HENKA_SUCCESS)
        clock->offset_seconds = offset_seconds;
    return result;
}

henka_result henka_celestial_clock_advance(henka_scene* scene,
    henka_celestial_clock* clock, int64_t delta_seconds)
{
    if (scene == NULL || clock == NULL || clock->offset_seconds < -CELESTIAL_MAX_OFFSET ||
        clock->offset_seconds > CELESTIAL_MAX_OFFSET)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (delta_seconds < -CELESTIAL_MAX_OFFSET - clock->offset_seconds ||
        delta_seconds > CELESTIAL_MAX_OFFSET - clock->offset_seconds)
        return HENKA_ERROR_NUMERIC_RANGE;
    return henka_celestial_clock_seek(scene, clock, clock->offset_seconds + delta_seconds);
}
