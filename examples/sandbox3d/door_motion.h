#ifndef SANDBOX3D_DOOR_MOTION_H
#define SANDBOX3D_DOOR_MOTION_H
#include <henka/scene_document.h>
#include <math.h>
#include <float.h>

/* Session-owned derived motion; authored descriptor remains immutable. */
typedef struct sandbox3d_door_motion
{
    bool enabled,requested,completed;
    henka_vec3 pivot,rotation;
    uint32_t duration_ticks,elapsed_ticks;
    henka_scene_document_id actor_id;
} sandbox3d_door_motion;

static henka_result sandbox3d_door_motion_prepare(sandbox3d_door_motion* state,
    const henka_scene_document_hinged_door* authored,henka_transform closed)
{
    *state=(sandbox3d_door_motion){0};
    if(!authored->enabled) return HENKA_SUCCESS;
    const henka_vec3 hinge={authored->hinge_local.x*closed.scale.x,
        authored->hinge_local.y*closed.scale.y,authored->hinge_local.z*closed.scale.z};
    const henka_vec3 pivot=henka_vec3_add(closed.position,henka_quat_rotate_vec3(closed.rotation,hinge));
    const henka_vec3 rotation=henka_quat_rotate_vec3(closed.rotation,authored->rotation_local);
    if(!isfinite(pivot.x)||!isfinite(pivot.y)||!isfinite(pivot.z)||
       !isfinite(rotation.x)||!isfinite(rotation.y)||!isfinite(rotation.z)||
       !authored->duration_ticks) return HENKA_ERROR_NUMERIC_RANGE;
    state->enabled=true;state->pivot=pivot;state->rotation=rotation;
    state->duration_ticks=authored->duration_ticks;
    return HENKA_SUCCESS;
}

/* One complete first certificate prevents partially opening against a
 * blocker already present. Each subsequent actual motion is certified again. */
static henka_result sandbox3d_door_motion_request(sandbox3d_door_motion* state,
    henka_physics_world* world,henka_physics_body_id body,henka_scene_document_id actor)
{
    if(!state->enabled||state->requested||state->completed) return HENKA_SUCCESS;
    const double remaining=(double)(state->duration_ticks-state->elapsed_ticks)/state->duration_ticks;
    const henka_vec3 delta=henka_vec3_scale(state->rotation,(float)remaining);
    henka_physics_sweep_hit hit;
    henka_result r=henka_physics_body_sweep_rotate_about_point(world,body,state->pivot,delta,&hit);
    if(r!=HENKA_SUCCESS||hit.hit) return r;
    state->requested=true;state->actor_id=actor;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_door_motion_advance(sandbox3d_door_motion* state,
    henka_physics_world* world,henka_physics_body_id body,bool* finished)
{
    *finished=false;
    if(!state->requested||state->completed) return HENKA_SUCCESS;
    const henka_vec3 delta=henka_vec3_scale(state->rotation,1.0f/(float)state->duration_ticks);
    henka_physics_body_state before,after;
    henka_result r=henka_physics_body_get_state(world,body,&before);
    if(r!=HENKA_SUCCESS)return r;
    henka_physics_sweep_hit hit;
    r=henka_physics_body_try_rotate_about_point(world,body,state->pivot,delta,&hit);
    if(r!=HENKA_SUCCESS)return r;
    if(hit.hit)
    {
        /* Stay at the last certified pose. A new explicit interaction may retry. */
        state->requested=false;
        return HENKA_SUCCESS;
    }
    r=henka_physics_body_get_state(world,body,&after);
    if(r!=HENKA_SUCCESS)return r;
    if(before.transform.rotation.x==after.transform.rotation.x &&
       before.transform.rotation.y==after.transform.rotation.y &&
       before.transform.rotation.z==after.transform.rotation.z &&
       before.transform.rotation.w==after.transform.rotation.w)
        return HENKA_ERROR_NUMERIC_RANGE;
    if(++state->elapsed_ticks==state->duration_ticks)
    {
        state->completed=true;state->requested=false;*finished=true;
    }
    return HENKA_SUCCESS;
}
#endif
