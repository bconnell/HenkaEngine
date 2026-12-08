#include <henka/solar_position.h>

#include <math.h>
#include <stddef.h>

static const double solar_pi = 3.14159265358979323846;

static int solar_in_range(double value, double minimum, double maximum)
{
    return isfinite(value) && value >= minimum && value <= maximum;
}

henka_result henka_celestial_light_direction(double latitude_degrees,
    double declination_degrees, double hour_angle_degrees, henka_vec3* out)
{
    if (out == NULL || !solar_in_range(latitude_degrees, -90.0, 90.0) ||
        !solar_in_range(declination_degrees, -90.0, 90.0) ||
        !solar_in_range(hour_angle_degrees, -180.0, 180.0))
        return HENKA_ERROR_INVALID_ARGUMENT;

    const double radians = solar_pi / 180.0;
    const double latitude = latitude_degrees * radians;
    const double declination = declination_degrees * radians;
    const double hour = hour_angle_degrees * radians;
    const double horizontal = cos(declination) * cos(hour);
    const double vertical = sin(declination);
    const henka_vec3 direction = {
        (float)(cos(declination) * sin(hour)),
        (float)(-(sin(latitude) * vertical + cos(latitude) * horizontal)),
        (float)(cos(latitude) * vertical - sin(latitude) * horizontal)
    };
    *out = direction;
    return HENKA_SUCCESS;
}

henka_result henka_solar_position_evaluate(double julian_date,
    double latitude_degrees, double longitude_degrees, henka_solar_position* out)
{
    if (out == NULL || !solar_in_range(julian_date, 2451545.0 - 36525.0, 2451545.0 + 36525.0) ||
        !solar_in_range(latitude_degrees, -90.0, 90.0) ||
        !solar_in_range(longitude_degrees, -180.0, 180.0))
        return HENKA_ERROR_INVALID_ARGUMENT;

    /* US Naval Observatory, Computing Approximate Solar Coordinates.
     * https://aa.usno.navy.mil/faq/sun_approx */
    const double radians = solar_pi / 180.0;
    const double days = julian_date - 2451545.0;
    const double anomaly = remainder(357.529 + 0.98560028 * days, 360.0) * radians;
    const double mean_longitude = remainder(280.459 + 0.98564736 * days, 360.0) * radians;
    const double longitude = mean_longitude +
        (1.915 * sin(anomaly) + 0.020 * sin(2.0 * anomaly)) * radians;
    const double obliquity = (23.439 - 0.00000036 * days) * radians;
    const double right_ascension = atan2(cos(obliquity) * sin(longitude), cos(longitude));
    const double declination = asin(sin(obliquity) * sin(longitude)) / radians;
    const double equation_of_time = remainder(mean_longitude - right_ascension, 2.0 * solar_pi);
    const double midnight_date = julian_date + 0.5;
    const double utc_fraction = midnight_date - floor(midnight_date);
    const double hour_angle = remainder(360.0 * (utc_fraction - 0.5) +
        longitude_degrees + equation_of_time / radians, 360.0);
    const double distance = 1.00014 - 0.01671 * cos(anomaly) - 0.00014 * cos(2.0 * anomaly);
    henka_solar_position candidate;
    const henka_result result = henka_celestial_light_direction(latitude_degrees,
        declination, hour_angle, &candidate.direction);
    if (result != HENKA_SUCCESS)
        return result;
    candidate.angular_radius = (float)(0.2666 * radians / distance);
    *out = candidate;
    return HENKA_SUCCESS;
}
