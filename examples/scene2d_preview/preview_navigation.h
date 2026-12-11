#ifndef HENKA_PREVIEW_NAVIGATION_H
#define HENKA_PREVIEW_NAVIGATION_H

#include <stdbool.h>
#include <float.h>
#include <math.h>

typedef struct preview_pointer { float x,y; } preview_pointer;

/* Window coordinates and deltas are logical pixels; the 2D camera uses
 * framebuffer pixels. Outside points are rejected when inside is required.
 * On failure the output remains unchanged. */
static inline bool preview_scale_pointer(float x,float y,int ww,int wh,int fw,int fh,
    bool inside,preview_pointer* out)
{
    if (!out || ww<=0 || wh<=0 || fw<=0 || fh<=0 || fw>16384 || fh>16384 ||
        !isfinite(x) || !isfinite(y)) return false;
    if (inside && !(x>=0.0f && y>=0.0f && (double)x<ww && (double)y<wh)) return false;
    const double sx=(double)x*fw/ww,sy=(double)y*fh/wh;
    if (fabs(sx)>FLT_MAX || fabs(sy)>FLT_MAX) return false;
    const preview_pointer next={(float)sx,(float)sy};
    if (inside && !(next.x>=0.0f && next.y>=0.0f &&
        (double)next.x<fw && (double)next.y<fh)) return false;
    *out=next;
    return true;
}

/* Bound a single event, including high-resolution wheel devices. Fractional
 * wheel increments remain meaningful; zero is an identity operation. */
static inline bool preview_wheel_factor(float wheel,float* out)
{
    if (!out || !isfinite(wheel)) return false;
    const float steps=fmaxf(-8.0f,fminf(8.0f,wheel));
    *out=powf(1.25f,steps);
    return true;
}
#endif
