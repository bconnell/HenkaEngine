#ifndef SANDBOX3D_SCULPT_CAPTURE_H
#define SANDBOX3D_SCULPT_CAPTURE_H
#include <henka/authoring_sculpt.h>
#include <henka/camera.h>
#include <henka/core.h>
#include <henka/scene.h>
#include <math.h>
#include <henka/memory.h>

typedef struct sandbox3d_sculpt_capture
{
    bool viewport, armed, active, live;
    henka_vec2 sampled_mouse;
    henka_entity owner;
    uint64_t revision, frame;
    henka_camera camera;
    henka_transform transform;
    henka_viewport bounds;
    henka_authoring_sculpt_dab brush;
    uint32_t symmetry_axes;
    henka_authoring_sculpt_dab* samples;
    size_t count, capacity, admitted, processed;
    henka_vec3 previous_center;
    henka_vec3 deferred_center;
    bool has_deferred_center;
} sandbox3d_sculpt_capture;

static inline void sandbox3d_sculpt_finish(sandbox3d_sculpt_capture* stroke)
{
    henka_free(stroke->samples);
    stroke->samples = NULL;
    stroke->symmetry_axes=0U;
    stroke->has_deferred_center=false;
    stroke->count = stroke->capacity = stroke->admitted = stroke->processed = 0;
    stroke->armed = stroke->active = stroke->live = false;
}

/* The preview already owns the result of the previous frame. Keep
 * its last center for spacing and reuse the buffer for the next batch. */
static inline void sandbox3d_sculpt_accept_frame(sandbox3d_sculpt_capture* stroke)
{
    if (!stroke->count) return;
    stroke->previous_center=stroke->samples[stroke->count-1].center;
    stroke->processed+=stroke->count;
    stroke->count=0;
}

/* Each center must be a real surface hit. Never bridge empty space by
 * interpolating a straight line through the interior of the mesh. */
static inline henka_result sandbox3d_sculpt_sample(sandbox3d_sculpt_capture* stroke,
    henka_vec3 point, bool final)
{
    if (!stroke->active || !(stroke->brush.radius>0) || !isfinite(stroke->brush.radius) ||
        !isfinite(point.x) || !isfinite(point.y) || !isfinite(point.z))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (stroke->count || stroke->processed)
    {
        const henka_vec3 p=stroke->count ? stroke->samples[stroke->count-1U].center : stroke->previous_center;
        const double x=(double)p.x-point.x,y=(double)p.y-point.y,z=(double)p.z-point.z;
        const double distance=hypot(hypot(x,y),z);
        if (distance==0 || (!final && distance<0.25*stroke->brush.radius))
        {
            /* Release can arrive in a later frame without further motion.
             * Retain the original surface hit, never a displaced re-pick. */
            stroke->has_deferred_center=distance!=0;
            stroke->deferred_center=point;
            return HENKA_SUCCESS;
        }
    }
    if (stroke->count >= stroke->admitted || stroke->count >= SIZE_MAX-stroke->processed) return HENKA_ERROR_LIMIT;
    if (stroke->count == stroke->capacity)
    {
        const size_t maximum = SIZE_MAX / sizeof(*stroke->samples);
        if (stroke->count >= maximum) return HENKA_ERROR_LIMIT;
        size_t next = stroke->capacity ? stroke->capacity * 2U : 8U;
        if (next > maximum) next = maximum;
        if (next > stroke->admitted) next = stroke->admitted;
        henka_authoring_sculpt_dab* samples = henka_realloc(stroke->samples, next * sizeof(*samples));
        if (!samples) return HENKA_ERROR_OUT_OF_MEMORY;
        stroke->samples = samples;
        stroke->capacity = next;
    }
    stroke->has_deferred_center=false;
    stroke->samples[stroke->count]=stroke->brush;
    stroke->samples[stroke->count++].center=point;
    return HENKA_SUCCESS;
}
#endif
