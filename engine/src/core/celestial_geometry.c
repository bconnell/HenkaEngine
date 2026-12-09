#include <henka/celestial_geometry.h>

#include <math.h>
#include <stddef.h>

static const double radians = 0.017453292519943295769;

static int in_range(double value, double minimum, double maximum)
{
    return isfinite(value) && value >= minimum && value <= maximum;
}

henka_result henka_star_frame_evaluate(double julian_date, double latitude_degrees,
    double longitude_degrees, henka_star_frame* out)
{
    if (out == NULL || !in_range(julian_date, 2451545.0 - 36525.0, 2451545.0 + 36525.0) ||
        !in_range(latitude_degrees, -90.0, 90.0) || !in_range(longitude_degrees, -180.0, 180.0))
        return HENKA_ERROR_INVALID_ARGUMENT;

    /* USNO approximate mean sidereal time, reduced UT1 expression.
     * https://aa.usno.navy.mil/faq/GAST */
    const double days = julian_date - 2451545.0;
    const double centuries = days / 36525.0;
    double degrees = fmod(15.0 * (18.697375 + 24.065709824279 * days +
        0.0000258 * centuries * centuries) + longitude_degrees, 360.0);
    if (degrees < 0.0) degrees += 360.0;
    if (degrees >= 360.0) degrees = 0.0;
    const double s = sin(degrees * radians), c = cos(degrees * radians);
    const double sl = sin(latitude_degrees * radians), cl = cos(latitude_degrees * radians);
    const henka_star_frame candidate = {
        {(float)-s, (float)(cl * c), (float)(sl * c)},
        {(float)c, (float)(cl * s), (float)(sl * s)},
        {0.0f, (float)sl, (float)-cl}, degrees
    };
    *out = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_star_direction_evaluate(double julian_date, double latitude_degrees,
    double longitude_degrees, double right_ascension_degrees,
    double declination_degrees, henka_vec3* out)
{
    if (out == NULL || !in_range(right_ascension_degrees, 0.0, 360.0) ||
        !in_range(declination_degrees, -90.0, 90.0))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_star_frame frame;
    const henka_result result = henka_star_frame_evaluate(julian_date, latitude_degrees,
        longitude_degrees, &frame);
    if (result != HENKA_SUCCESS) return result;
    const double ra = right_ascension_degrees * radians;
    const double dec = declination_degrees * radians;
    const double x = cos(dec) * cos(ra), y = cos(dec) * sin(ra), z = sin(dec);
    const henka_vec3 candidate = {
        (float)(x * frame.equatorial_x.x + y * frame.equatorial_y.x + z * frame.equatorial_z.x),
        (float)(x * frame.equatorial_x.y + y * frame.equatorial_y.y + z * frame.equatorial_z.y),
        (float)(x * frame.equatorial_x.z + y * frame.equatorial_y.z + z * frame.equatorial_z.z)
    };
    *out = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_lunar_disc_mask(double x, double y, double fraction, float* out)
{
    if (out == NULL || !in_range(x, -1.0, 1.0) || !in_range(y, -1.0, 1.0) ||
        !in_range(fraction, 0.0, 1.0))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const double radius_squared = x * x + y * y;
    float value = 0.0f;
    if (radius_squared <= 1.0 && fraction > 0.0)
    {
        const double cosine = 2.0 * fraction - 1.0;
        const double sine = sqrt(fmax(0.0, 1.0 - cosine * cosine));
        const double depth = sqrt(fmax(0.0, 1.0 - radius_squared));
        value = fraction == 1.0 || x * sine + depth * cosine > 0.0 ? 1.0f : 0.0f;
    }
    *out = value;
    return HENKA_SUCCESS;
}
