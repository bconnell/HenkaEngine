#ifndef SANDBOX3D_SCULPT_CAPTURE_H
#define SANDBOX3D_SCULPT_CAPTURE_H
#include <henka/authoring_sculpt.h>
#include <henka/camera.h>
#include <henka/core.h>
#include <henka/scene.h>
#include <math.h>

typedef struct sandbox3d_sculpt_capture
{
    bool viewport, armed, active;
    henka_entity owner;
    uint64_t revision, frame;
    henka_camera camera;
    henka_transform transform;
    henka_viewport bounds;
    henka_authoring_sculpt_dab brush;
    henka_authoring_sculpt_dab samples[HENKA_AUTHORING_SCULPT_MAX_DABS];
    size_t count;
} sandbox3d_sculpt_capture;

/* Each center must be a real surface hit. Never bridge empty space by
 * interpolating a straight line through the interior of the mesh. */
static inline henka_result sandbox3d_sculpt_sample(sandbox3d_sculpt_capture* stroke,
    henka_vec3 point, bool final)
{
    if (!stroke->active || !(stroke->brush.radius>0) || !isfinite(stroke->brush.radius) ||
        !isfinite(point.x) || !isfinite(point.y) || !isfinite(point.z))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (stroke->count)
    {
        const henka_vec3 p=stroke->samples[stroke->count-1U].center;
        const double x=(double)p.x-point.x,y=(double)p.y-point.y,z=(double)p.z-point.z;
        const double distance=hypot(hypot(x,y),z);
        if (distance==0 || (!final && distance<0.25*stroke->brush.radius)) return HENKA_SUCCESS;
    }
    if (stroke->count>=HENKA_AUTHORING_SCULPT_MAX_DABS) return HENKA_ERROR_LIMIT;
    stroke->samples[stroke->count]=stroke->brush;
    stroke->samples[stroke->count++].center=point;
    return HENKA_SUCCESS;
}
#endif
