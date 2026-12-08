#ifndef HENKA_LUNAR_POSITION_H
#define HENKA_LUNAR_POSITION_H

#include <henka/solar_position.h>

typedef struct henka_lunar_position
{
    henka_vec3 direction;
    float angular_radius;
    float illuminated_fraction;
} henka_lunar_position;

/* Approximate geometric Moon at sea level, on a spherical Earth.
 * Same UT Julian date, geographic bounds and world axes as solar position.
 * Radius in radians; illuminated fraction in [0,1]. No refraction,
 * terrain horizon, eclipses, libration or photometric brightness model.
 * Output is unchanged on invalid input. */
henka_result henka_lunar_position_evaluate(double julian_date,
    double latitude_degrees, double longitude_degrees, henka_lunar_position* out);

#endif
