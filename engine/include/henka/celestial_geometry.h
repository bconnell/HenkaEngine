#ifndef HENKA_CELESTIAL_GEOMETRY_H
#define HENKA_CELESTIAL_GEOMETRY_H

#include <henka/math.h>
#include <henka/result.h>

/* Equatorial mean-of-date basis expressed in world coordinates (+X east,
 * +Y up, -Z north). Each axis is an outward unit vector. */
typedef struct henka_star_frame
{
    henka_vec3 equatorial_x;
    henka_vec3 equatorial_y;
    henka_vec3 equatorial_z;
    double sidereal_degrees;
} henka_star_frame;

/* UT1 Julian date within 36525 days of J2000; east-positive longitude.
 * Mean sidereal time, without nutation, refraction or proper motion. */
henka_result henka_star_frame_evaluate(double julian_date, double latitude_degrees,
    double longitude_degrees, henka_star_frame* out);

/* Right ascension [0,360] and declination [-90,90], mean equator/equinox
 * of date (not a J2000 catalog without precession). Returns outward ray. */
henka_result henka_star_direction_evaluate(double julian_date, double latitude_degrees,
    double longitude_degrees, double right_ascension_degrees,
    double declination_degrees, henka_vec3* out);

/* Projected spherical lunar disc. x points toward projected sunlight;
 * y is perpendicular. Coordinates lie in [-1,1]; outside disc is dark.
 * Fraction is the geometric illuminated fraction [0,1]. Returns 0 or 1
 * before filtering, with no photometric BRDF or atmospheric extinction.
 * All functions leave output unchanged on invalid input. */
henka_result henka_lunar_disc_mask(double x, double y, double fraction, float* out);

#endif
