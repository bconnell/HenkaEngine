#include <henka/lunar_position.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "lunar check failed at line %d: %s\n", __LINE__, #condition); \
    return 1; } } while (0)

/* Independent Swiss Ephemeris Moshier geometric topocentric reference.
 * Values are observations, not a bundled ephemeris or runtime dependency. */
static const double fixtures[][8] = {
    {2460409.25, 0, 0, 0.99058512, 0.01608868, 0.13594953, 0.00482846, 0.00001147},
    {2460424.0, 40, -90, 0.96930658, 0.22834105, -0.09113242, 0.00431737, 0.99760775},
    {2451545.0, 90, 180, -0.83017099, 0.20430457, 0.51872513, 0.00430371, 0.23008687},
    {2451545.0, -90, -180, -0.83514504, -0.17384750, -0.52183312, 0.00432950, 0.23008687},
    {2446985.666108219, 16.849779102630066, 47.50727371262931,
        0.59474011, 0.76303182, -0.25311389, 0.00473920, 0.93944809},
    {2424435.966250886, -30.62348293871308, 125.79303242362931,
        0.10684218, 0.96700164, -0.23128462, 0.00424518, 0.25749645}
};

static double uniform(uint32_t* state, double lower, double upper)
{
    *state = *state * UINT32_C(1664525) + UINT32_C(1013904223);
    return lower + (upper - lower) * ((double)*state / (double)UINT32_MAX);
}

int main(void)
{
    henka_lunar_position p = {{0, 0, 0}, 0, 0};
    for (size_t i = 0; i < sizeof(fixtures) / sizeof(fixtures[0]); ++i)
    {
        const double* row = fixtures[i];
        CHECK(henka_lunar_position_evaluate(row[0], row[1], row[2], &p) == HENKA_SUCCESS);
        const double dx = p.direction.x - row[3];
        const double dy = p.direction.y - row[4];
        const double dz = p.direction.z - row[5];
        CHECK(dx * dx + dy * dy + dz * dz < 0.00001904); /* 0.25 degrees */
        CHECK(fabs(p.angular_radius - row[6]) < 0.00005);
        CHECK(fabs(p.illuminated_fraction - row[7]) < 0.015);
    }
    const henka_lunar_position prior = p;
    CHECK(henka_lunar_position_evaluate(NAN, 0, 0, &p) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_lunar_position_evaluate(2451545.0, INFINITY, 0, &p) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_lunar_position_evaluate(2451545.0, 0, 181, &p) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_lunar_position_evaluate(2451545.0 + 36526.0, 0, 0, &p) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_lunar_position_evaluate(2451545.0, 0, 0, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(p.direction.x == prior.direction.x && p.direction.y == prior.direction.y &&
        p.direction.z == prior.direction.z && p.angular_radius == prior.angular_radius &&
        p.illuminated_fraction == prior.illuminated_fraction);
    uint32_t seed = UINT32_C(20261208);
    for (unsigned int i = 0; i < 20000U; ++i)
    {
        const double jd = uniform(&seed, 2451545.0 - 36525.0, 2451545.0 + 36525.0);
        const double lat = uniform(&seed, -90.0, 90.0);
        const double lon = uniform(&seed, -180.0, 180.0);
        CHECK(henka_lunar_position_evaluate(jd, lat, lon, &p) == HENKA_SUCCESS);
        const double length = hypot(hypot(p.direction.x, p.direction.y), p.direction.z);
        CHECK(fabs(length - 1.0) < 1e-7);
        CHECK(p.angular_radius > 0.0038f && p.angular_radius < 0.0054f);
        CHECK(p.illuminated_fraction >= 0 && p.illuminated_fraction <= 1);
    }
    puts("lunar position: six reference fixtures, 20000 randomized cases and invalid-input checks passed");
    return 0;
}
