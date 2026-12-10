#include <henka/solar_position.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "solar check failed at line %d: %s\n", __LINE__, #condition); \
    return 1; } } while (0)

static int close_value(double a, double b, double tolerance)
{
    return fabs(a - b) <= tolerance;
}

static double squared_length(henka_vec3 v)
{
    return (double)v.x * v.x + (double)v.y * v.y + (double)v.z * v.z;
}

static uint32_t next_random(uint32_t* state)
{
    *state = *state * UINT32_C(1664525) + UINT32_C(1013904223);
    return *state;
}

static double uniform(uint32_t* state, double lower, double upper)
{
    return lower + (upper - lower) * ((double)next_random(state) / (double)UINT32_MAX);
}

int main(void)
{
    henka_vec3 v = {0};
    CHECK(henka_celestial_light_direction(0, 0, 0, &v) == HENKA_SUCCESS);
    CHECK(close_value(v.y, -1, 1e-6));
    CHECK(henka_celestial_light_direction(0, 0, -90, &v) == HENKA_SUCCESS);
    CHECK(close_value(v.x, -1, 1e-6) && close_value(v.y, 0, 1e-6));
    CHECK(henka_celestial_light_direction(0, 0, 90, &v) == HENKA_SUCCESS);
    CHECK(close_value(v.x, 1, 1e-6) && close_value(v.y, 0, 1e-6));
    CHECK(henka_celestial_light_direction(45, 0, 0, &v) == HENKA_SUCCESS);
    CHECK(close_value(v.y, -sqrt(0.5), 1e-6) && close_value(v.z, -sqrt(0.5), 1e-6));
    CHECK(henka_celestial_light_direction(90, 23.5, 180, &v) == HENKA_SUCCESS);
    CHECK(close_value(v.y, -sin(23.5 * 3.14159265358979323846 / 180.0), 1e-6));
    CHECK(henka_celestial_light_direction(NAN, 0, 0, &v) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_celestial_light_direction(0, 91, 0, &v) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_celestial_light_direction(0, 0, 181, &v) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_celestial_light_direction(0, 0, 0, NULL) == HENKA_ERROR_INVALID_ARGUMENT);

    henka_solar_position equinox, summer, winter, other, dateline;
    /* March 20, June 21 and December 21, 2024 at noon UTC. */
    CHECK(henka_solar_position_evaluate(2460390.0, 0, 0, &equinox) == HENKA_SUCCESS);
    CHECK(equinox.direction.y < -0.998f);
    CHECK(henka_solar_position_evaluate(2460483.0, 40, 0, &summer) == HENKA_SUCCESS);
    CHECK(henka_solar_position_evaluate(2460666.0, 40, 0, &winter) == HENKA_SUCCESS);
    CHECK(close_value(summer.direction.y, -cos(16.56 * 3.14159265358979323846 / 180.0), 0.005));
    CHECK(close_value(winter.direction.y, -cos(63.44 * 3.14159265358979323846 / 180.0), 0.005));
    CHECK(winter.angular_radius > summer.angular_radius);
    CHECK(henka_solar_position_evaluate(2460390.0, 0, 180, &dateline) == HENKA_SUCCESS);
    CHECK(henka_solar_position_evaluate(2460390.0, 0, -180, &other) == HENKA_SUCCESS);
    CHECK(close_value(dateline.direction.x, other.direction.x, 1e-6));
    CHECK(close_value(dateline.direction.y, other.direction.y, 1e-6));
    CHECK(dateline.direction.y > 0.998f);

    other = equinox;
    CHECK(henka_solar_position_evaluate(INFINITY, 0, 0, &other) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_solar_position_evaluate(2451545.0 + 36526.0, 0, 0, &other) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_solar_position_evaluate(2451545.0, -91, 0, &other) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_solar_position_evaluate(2451545.0, 0, -181, &other) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_solar_position_evaluate(2451545.0, 0, 0, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(other.direction.x == equinox.direction.x && other.direction.y == equinox.direction.y &&
        other.direction.z == equinox.direction.z && other.angular_radius == equinox.angular_radius);

    uint32_t random = UINT32_C(20261208);
    for (unsigned int i = 0; i < 20000U; ++i)
    {
        const double jd = uniform(&random, 2451545.0 - 36525.0, 2451545.0 + 36525.0);
        const double latitude = uniform(&random, -90.0, 90.0);
        const double longitude = uniform(&random, -180.0, 180.0);
        CHECK(henka_solar_position_evaluate(jd, latitude, longitude, &other) == HENKA_SUCCESS);
        CHECK(close_value(squared_length(other.direction), 1.0, 2e-7));
        CHECK(other.angular_radius > 0.0045f && other.angular_radius < 0.0048f);
        CHECK(henka_solar_position_evaluate(jd, -latitude, longitude, &dateline) == HENKA_SUCCESS);
        CHECK(close_value(other.direction.x, dateline.direction.x, 1e-6));
        CHECK(close_value(squared_length(dateline.direction), 1.0, 2e-7));
    }
    printf("solar position: 20000 randomized observations plus cardinal, seasonal, dateline and invalid-input checks passed\n");
    return 0;
}
