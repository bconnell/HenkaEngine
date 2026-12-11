#include <henka/star_precession.h>
#include <math.h>
#include <stddef.h>

henka_result henka_star_precession_evaluate(double tt_julian_date,
    henka_star_precession* out)
{
    if (!out || !isfinite(tt_julian_date) || tt_julian_date < 2415020.0 ||
        tt_julian_date > 2488070.0) return HENKA_ERROR_INVALID_ARGUMENT;
    const double t = (tt_julian_date - 2451545.0) / 36525.0;
    const double arcsec = 4.8481368110953599359e-6;
    /* IAU 1976 polynomials, Lieske et al.; see University of Tokyo S2E
     * Specification of Earth Rotation, Precession section. */
    const double a = arcsec * t * (2306.2181 + t * (0.30188 + t * 0.017998));
    const double b = arcsec * t * (2004.3109 + t * (-0.42665 - t * 0.041833));
    const double c = arcsec * t * (2306.2181 + t * (1.09468 + t * 0.018203));
    const double sa = sin(a), ca = cos(a), sb = sin(b), cb = cos(b), sc = sin(c), cc = cos(c);
    const henka_star_precession next = {{
        {cc * cb * ca - sc * sa, -cc * cb * sa - sc * ca, -cc * sb},
        {sc * cb * ca + cc * sa, -sc * cb * sa + cc * ca, -sc * sb},
        {sb * ca, -sb * sa, cb}
    }};
    *out = next;
    return HENKA_SUCCESS;
}

static henka_vec3 project_axis(const henka_star_frame* frame,
    const henka_star_precession* p, size_t axis)
{
    const double x = p->matrix[0][axis], y = p->matrix[1][axis], z = p->matrix[2][axis];
    return (henka_vec3){
        (float)(x * frame->equatorial_x.x + y * frame->equatorial_y.x + z * frame->equatorial_z.x),
        (float)(x * frame->equatorial_x.y + y * frame->equatorial_y.y + z * frame->equatorial_z.y),
        (float)(x * frame->equatorial_x.z + y * frame->equatorial_y.z + z * frame->equatorial_z.z)};
}

henka_result henka_star_j2000_frame_evaluate(double tt_julian_date,
    double ut1_julian_date, double latitude_degrees, double longitude_degrees,
    henka_star_frame* out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_star_precession precession;
    henka_star_frame frame;
    henka_result r = henka_star_precession_evaluate(tt_julian_date, &precession);
    if (r == HENKA_SUCCESS) r = henka_star_frame_evaluate(ut1_julian_date,
        latitude_degrees, longitude_degrees, &frame);
    if (r != HENKA_SUCCESS) return r;
    const henka_star_frame next = {project_axis(&frame, &precession, 0U),
        project_axis(&frame, &precession, 1U), project_axis(&frame, &precession, 2U),
        frame.sidereal_degrees};
    *out = next;
    return HENKA_SUCCESS;
}
