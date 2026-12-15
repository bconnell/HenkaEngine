#include <henka/star_precession.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static double dot(henka_vec3 a, henka_vec3 b)
{
    return (double)a.x*b.x + (double)a.y*b.y + (double)a.z*b.z;
}
static double sample(uint32_t* seed, double low, double high)
{
    *seed = *seed * UINT32_C(1664525) + UINT32_C(1013904223);
    return low + (high-low)*(double)*seed/(double)UINT32_MAX;
}
int main(void)
{
    henka_star_precession p;
    henka_star_frame frame, date;
    /* Numerical oracle: ERFA pmat76 reference fixture, MJD 50123.9999. */
    const double expected[3][3] = {
        {0.9999995504328350733, 0.0008696632209480961, 0.0003779153474959888},
        {-0.0008696632209485112, 0.9999996218428560614, -0.0000001643284776112},
        {-0.0003779153474950335, -0.0000001643306746147, 0.9999999285899790119}};
    CHECK(henka_star_precession_evaluate(2400000.5 + 50123.9999, &p) == HENKA_SUCCESS);
    for (size_t i = 0U; i < 3U; ++i)
        for (size_t j = 0U; j < 3U; ++j) CHECK(fabs(p.matrix[i][j] - expected[i][j]) < 2e-12);
    CHECK(henka_star_precession_evaluate(2451545.0, &p) == HENKA_SUCCESS);
    for (size_t i = 0U; i < 3U; ++i)
        for (size_t j = 0U; j < 3U; ++j) CHECK(p.matrix[i][j] == (i == j ? 1.0 : 0.0));
    uint32_t seed = UINT32_C(20261210);
    for (size_t n = 0U; n < 10000U; ++n)
    {
        const double jd = sample(&seed, 2415020.0, 2488070.0);
        const double lat = sample(&seed, -90.0, 90.0), lon = sample(&seed, -180.0, 180.0);
        CHECK(henka_star_precession_evaluate(jd, &p) == HENKA_SUCCESS);
        for (size_t i = 0U; i < 3U; ++i)
            for (size_t j = 0U; j < 3U; ++j)
            {
                double d = 0.0;
                for (size_t k = 0U; k < 3U; ++k) d += p.matrix[k][i] * p.matrix[k][j];
                CHECK(fabs(d - (i == j ? 1.0 : 0.0)) < 1e-14);
            }
        CHECK(henka_star_frame_evaluate(jd, lat, lon, &date) == HENKA_SUCCESS);
        CHECK(henka_star_j2000_frame_evaluate(jd, jd, lat, lon, &frame) == HENKA_SUCCESS);
        CHECK(frame.sidereal_degrees == date.sidereal_degrees);
        const henka_vec3 axes[3] = {frame.equatorial_x, frame.equatorial_y, frame.equatorial_z};
        const henka_vec3 old[3] = {date.equatorial_x, date.equatorial_y, date.equatorial_z};
        for (size_t i = 0U; i < 3U; ++i)
            for (size_t j = 0U; j < 3U; ++j)
            {
                CHECK(fabs(dot(axes[i], axes[j]) - (i == j ? 1.0 : 0.0)) < 3e-7);
                CHECK(fabs(dot(old[i], axes[j]) - p.matrix[i][j]) < 3e-7);
            }
    }
    const henka_star_precession prior = p;
    const henka_star_frame saved = frame;
    CHECK(henka_star_precession_evaluate(NAN, &p) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_star_precession_evaluate(2488071.0, &p) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_star_j2000_frame_evaluate(2451545.0, NAN, 0, 0, &frame) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_star_j2000_frame_evaluate(2451545.0, 2451545.0, 91, 0, &frame) == HENKA_ERROR_INVALID_ARGUMENT);
    for (size_t i = 0U; i < 3U; ++i)
        for (size_t j = 0U; j < 3U; ++j) CHECK(p.matrix[i][j] == prior.matrix[i][j]);
    CHECK(frame.sidereal_degrees == saved.sidereal_degrees && frame.equatorial_x.x == saved.equatorial_x.x);
    puts("J2000 precession: reference matrix, identity, 10000 frame/rotation checks and rejection preservation passed");
    return 0;
}
