#ifndef HENKA_CELESTIAL_CLOCK_H
#define HENKA_CELESTIAL_CLOCK_H

#include <henka/lunar_position.h>
#include <henka/scene.h>

typedef struct henka_celestial_clock
{
    double epoch_julian_date;
    double latitude_degrees;
    double longitude_degrees;
    float peak_sun_intensity;
    float full_moon_intensity;
    int64_t offset_seconds;
} henka_celestial_clock;

typedef struct henka_celestial_sample
{
    henka_solar_position sun;
    henka_lunar_position moon;
    float sun_intensity;
    float moon_intensity;
} henka_celestial_sample;

/* Deterministic integer seconds relative to a bounded UT epoch. No implicit
 * clock, accumulated floating-point increments, or scene ownership. The
 * solar intensity uses the positive sine of elevation; lunar intensity
 * uses illuminated fraction, an artistic approximation, not photometry.
 * Sample output is unchanged on failure. */
henka_result henka_celestial_clock_sample(const henka_celestial_clock* clock,
    int64_t offset_seconds, henka_celestial_sample* out);

/* Explicit procedural-scene projection. Disables the artistic solar clock,
 * sets manual sun/moon directions, radii, full Moon radiance and phase, and preserves
 * enable flags, colors, weather, stars, optics and borrowed resources.
 * Cursor is committed only after the existing scene setter succeeds.
 * Clock is caller-owned and is not serialized by the scene document. */
henka_result henka_celestial_clock_seek(henka_scene* scene,
    henka_celestial_clock* clock, int64_t offset_seconds);
henka_result henka_celestial_clock_advance(henka_scene* scene,
    henka_celestial_clock* clock, int64_t delta_seconds);

#endif
