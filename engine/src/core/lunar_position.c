#include <henka/lunar_position.h>

#include <math.h>
#include <stddef.h>

static const double radians = 0.017453292519943295769;

static double angle(double degrees)
{
    return remainder(degrees, 360.0) * radians;
}

henka_result henka_lunar_position_evaluate(double julian_date,
    double latitude_degrees, double longitude_degrees, henka_lunar_position* out)
{
    if (out == NULL || !isfinite(julian_date) || fabs(julian_date - 2451545.0) > 36525.0 ||
        !isfinite(latitude_degrees) || fabs(latitude_degrees) > 90.0 ||
        !isfinite(longitude_degrees) || fabs(longitude_degrees) > 180.0)
        return HENKA_ERROR_INVALID_ARGUMENT;

    /* Low-precision orbital elements and lunar perturbation coefficients:
     * Paul Schlyter, Computing planetary positions, sections 4 and 9.
     * https://www.stjarnhimlen.se/comp/ppcomp.html */
    const double d = julian_date - 2451543.5;
    const double node = angle(125.1228 - 0.0529538083 * d);
    const double peri = angle(318.0634 + 0.1643573223 * d);
    const double m = angle(115.3654 + 13.0649929509 * d);
    const double inclination = angle(5.1454);
    const double eccentricity = 0.0549;
    double eccentric_anomaly = m;
    for (unsigned int i = 0; i < 5U; ++i)
        eccentric_anomaly -= (eccentric_anomaly - eccentricity * sin(eccentric_anomaly) - m) /
            (1.0 - eccentricity * cos(eccentric_anomaly));
    const double x = cos(eccentric_anomaly) - eccentricity;
    const double y = sqrt(1.0 - eccentricity * eccentricity) * sin(eccentric_anomaly);
    double distance = 60.2666 * hypot(x, y);
    const double argument = atan2(y, x) + peri;
    double lon = node + atan2(cos(inclination) * sin(argument), cos(argument));
    double lat = asin(sin(inclination) * sin(argument));
    const double solar_m = angle(356.0470 + 0.9856002585 * d);
    const double solar_mean = solar_m + angle(282.9404 + 4.70935e-5 * d);
    const double f = m + peri;
    const double elong = f + node - solar_mean;
    lon += radians * (-1.274 * sin(m - 2.0 * elong) + 0.658 * sin(2.0 * elong)
        - 0.186 * sin(solar_m) - 0.059 * sin(2.0 * m - 2.0 * elong)
        - 0.057 * sin(m - 2.0 * elong + solar_m) + 0.053 * sin(m + 2.0 * elong)
        + 0.046 * sin(2.0 * elong - solar_m) + 0.041 * sin(m - solar_m)
        - 0.035 * sin(elong) - 0.031 * sin(m + solar_m)
        - 0.015 * sin(2.0 * f - 2.0 * elong) + 0.011 * sin(m - 4.0 * elong));
    lat += radians * (-0.173 * sin(f - 2.0 * elong) - 0.055 * sin(m - f - 2.0 * elong)
        - 0.046 * sin(m + f - 2.0 * elong) + 0.033 * sin(f + 2.0 * elong)
        + 0.017 * sin(2.0 * m + f));
    distance -= 0.58 * cos(m - 2.0 * elong) + 0.46 * cos(2.0 * elong);

    const double tilt = angle(23.4393 - 3.563e-7 * d);
    const double eq_x = cos(lat) * cos(lon);
    const double ecl_y = cos(lat) * sin(lon);
    const double ecl_z = sin(lat);
    const double eq_y = cos(tilt) * ecl_y - sin(tilt) * ecl_z;
    const double eq_z = sin(tilt) * ecl_y + cos(tilt) * ecl_z;
    /* Mean sidereal time, USNO approximate expression; UT approximates TT. */
    const double lst = angle(280.46061837 + 360.98564736629 * (julian_date - 2451545.0)
        + longitude_degrees);
    const double observer_lat = latitude_degrees * radians;
    const double meridian = eq_x * cos(lst) + eq_y * sin(lst);
    const double east = distance * (-eq_x * sin(lst) + eq_y * cos(lst));
    const double north = distance * (eq_z * cos(observer_lat) - meridian * sin(observer_lat));
    const double up = distance * (eq_z * sin(observer_lat) + meridian * cos(observer_lat)) - 1.0;
    const double topocentric_distance = hypot(hypot(east, north), up);
    const double sun_lon = solar_mean + radians * (1.915 * sin(solar_m) + 0.020 * sin(2.0 * solar_m));
    const henka_lunar_position candidate = {
        {(float)(-east / topocentric_distance), (float)(-up / topocentric_distance),
            (float)(north / topocentric_distance)},
        (float)asin(0.2725 / topocentric_distance),
        (float)(0.5 * (1.0 - cos(lat) * cos(lon - sun_lon)))
    };
    *out = candidate;
    return HENKA_SUCCESS;
}
