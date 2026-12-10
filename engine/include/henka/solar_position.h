#ifndef HENKA_SOLAR_POSITION_H
#define HENKA_SOLAR_POSITION_H

#include <henka/math.h>
#include <henka/result.h>

/* Right-handed world convention: +X east, +Y up, -Z north.
 * The result is the direction light travels, opposite the observed body.
 * Latitude/declination are in [-90,90]; hour angle is west-positive in
 * [-180,180]. Outputs are unchanged on failure. */
henka_result henka_celestial_light_direction(double latitude_degrees,
    double declination_degrees, double hour_angle_degrees, henka_vec3* out);

typedef struct henka_solar_position
{
    henka_vec3 direction;
    float angular_radius;
} henka_solar_position;

/* Approximate geometric Sun from explicit Universal Time Julian date,
 * within 36525 days of J2000.0. Longitude is east-positive in [-180,180].
 * Radius is in radians. No clock, refraction, terrain horizon or scene
 * mutation. Output can be used with the existing manual sun descriptor. */
henka_result henka_solar_position_evaluate(double julian_date,
    double latitude_degrees, double longitude_degrees, henka_solar_position* out);

#endif
