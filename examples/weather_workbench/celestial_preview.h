#ifndef HENKA_CELESTIAL_PREVIEW_H
#define HENKA_CELESTIAL_PREVIEW_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>

/* Horizontal scanline of a unit-radius lunar disc. The bright limb is
 * oriented to the right for the explanatory diagram, not the local sky.
 * Each interval is [left,right]; lit_left==right means no bright area. */
typedef struct celestial_preview_row
{
    double left;
    double right;
    double lit_left;
} celestial_preview_row;

static inline bool celestial_preview_lunar_row(double y, double fraction, celestial_preview_row* out)
{
    if (out == NULL || !isfinite(y) || fabs(y)>1.0 || !isfinite(fraction) ||
        fraction<0.0 || fraction>1.0) return false;
    const double width=sqrt(fmax(0.0,1.0-y*y));
    const celestial_preview_row candidate={-width,width,(1.0-2.0*fraction)*width};
    *out=candidate;
    return true;
}

#endif
