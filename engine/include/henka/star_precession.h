#ifndef HENKA_STAR_PRECESSION_H
#define HENKA_STAR_PRECESSION_H

#include <henka/celestial_geometry.h>

/* IAU 1976 mean equator/equinox precession from J2000.0 to date.
 * Row-major matrix maps a J2000 Cartesian column vector to mean-of-date.
 * TT and UT1 are explicit, independently bounded Julian dates, not UTC.
 * No nutation, frame bias, aberration, proper motion or refraction. */
typedef struct henka_star_precession
{
    double matrix[3][3];
} henka_star_precession;

henka_result henka_star_precession_evaluate(double tt_julian_date,
    henka_star_precession* out);

/* J2000 basis in Henka world space, for transforming a whole catalog with
 * one date/location evaluation. Same world convention as celestial_geometry.
 * sidereal_degrees remains local mean sidereal time of date. All operations
 * preserve outputs on rejection. */
henka_result henka_star_j2000_frame_evaluate(double tt_julian_date,
    double ut1_julian_date, double latitude_degrees, double longitude_degrees,
    henka_star_frame* out);

#endif
