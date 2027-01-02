#include "gait_playback.h"

#include <math.h>

static void sandbox3d_gait_orient(const henka_skeleton* rig,henka_skeleton_pose* pose,double yaw)
{
    if (yaw!=0.0)
    {
        const henka_quat q=henka_quat_from_axis_angle((henka_vec3){0,1,0},(float)yaw);
        /* A rig may have several independent roots. Rotate the whole
         * model around the actor pivot. Descendants inherit it once. */
        for (size_t i=0U;i<rig->count;++i)
        {
            if (rig->bones[i].parent!=HENKA_SKELETON_NO_PARENT) continue;
            pose->local[i].position=henka_quat_rotate_vec3(q,pose->local[i].position);
            pose->local[i].rotation=henka_quat_multiply(q,pose->local[i].rotation);
        }
    }
}

static double sandbox3d_gait_distance(const sandbox3d_gait_profile* g,size_t slot)
{
    if (slot==g->walk) return g->walk_distance;
    return slot==g->run || slot==g->left_turn || slot==g->right_turn?g->run_distance:0.0;
}

henka_result sandbox3d_gait_prepare(const sandbox3d_play_session* session,henka_scene* scene,
    henka_entity entity,const henka_skeleton* rig,const sandbox3d_gait_profile* g,
    henka_skeletal_clip* const* clips,size_t slot,sandbox3d_gait_state* next,
    henka_skeletal_player* p,henka_skeleton_pose* scratch)
{
    sandbox3d_character_motion m;
    henka_result r=sandbox3d_play_session_get_character_motion(session,next->clock.actor,&m);
    if (r!=HENKA_SUCCESS) return r;
    /* Friction can arrest the final velocity after nonzero displacement. */
    const double travel_speed=m.grounded_distance*SANDBOX3D_PLAY_TICKS_PER_SECOND;
    const bool moving=m.grounded && travel_speed>g->stationary_speed;
    const double change=next->has_heading?remainder(m.travel_heading-next->heading,2.0*acos(-1.0)):0.0;
    if (moving)
    {
        next->heading=m.travel_heading;
        next->has_heading=true;
        /* The controller reports world travel. Solve for the local facing
         * on the projected XZ basis before applying the skin rotation.
         * Keep turn selection and authored cycle distances in world units. */
        henka_transform world;
        r=henka_scene_get_entity_world_transform(scene,entity,&world);
        if (r!=HENKA_SUCCESS) return r;
        const henka_mat4 basis=henka_transform_to_mat4(world);
        const double xx=basis.m[0],xz=basis.m[8],zx=basis.m[2],zz=basis.m[10];
        const double determinant=xx*zz-xz*zx;
        if (!isfinite(determinant) || determinant==0.0) return HENKA_ERROR_NUMERIC_RANGE;
        const double dx=sin(m.travel_heading),dz=-cos(m.travel_heading);
        const double local_x=(zz*dx-xz*dz)/determinant;
        const double local_z=(xx*dz-zx*dx)/determinant;
        next->yaw=atan2(-local_x,-local_z);
    }
    else if (m.grounded) next->has_heading=false;
    /* Nested skeletal fades are deliberately forbidden. A significant turn
     * during a fade into idle/walk/run/stop therefore has to survive until
     * the next transition boundary instead of being consumed by heading
     * updates. A fade into a turn already represents reorientation; do not
     * queue the same ongoing turn again. Cancel deferred motion on stopping
     * or loss of ground so a later start cannot replay an old turn. */
    double turn_change=change;
    if (!moving) next->deferred_turn=0.0;
    else if (p->incoming)
    {
        if (next->target==g->left_turn || next->target==g->right_turn)
            next->deferred_turn=0.0;
        else if (next->deferred_turn!=0.0 || fabs(change)>=g->turn_radians)
            next->deferred_turn=remainder(next->deferred_turn+change,2.0*acos(-1.0));
    }
    else
    {
        turn_change=remainder(next->deferred_turn+change,2.0*acos(-1.0));
        next->deferred_turn=0.0;
    }
    size_t wanted=slot;
    if (!p->incoming && m.grounded)
    {
        if (!moving)
        {
            if (slot==g->stop) wanted=p->playing?g->stop:g->idle;
            else if (slot!=g->idle) wanted=g->stop;
        }
        else if (fabs(turn_change)>=g->turn_radians)
            wanted=turn_change>0.0?g->right_turn:g->left_turn;
        else wanted=travel_speed>=g->run_speed?g->run:g->walk;
    }
    const double source=sandbox3d_gait_distance(g,slot);
    if (!p->incoming && wanted!=slot)
    {
        const bool once=wanted==g->stop;
        uint64_t start=0U;
        if (source>0.0 && sandbox3d_gait_distance(g,wanted)>0.0)
        {
            /* Preserve normalized gait phase across unequal cycle lengths. */
            const double phase=((double)p->active_phase+next->clock.active_fraction)/
                henka_skeletal_clip_get_duration(p->active);
            const double scaled=phase*henka_skeletal_clip_get_duration(clips[wanted]);
            start=(uint64_t)scaled;
            next->clock.incoming_fraction=scaled-(double)start;
        }
        r=henka_skeletal_player_transition(p,clips[wanted],
            once?HENKA_SKELETAL_CLAMP:HENKA_SKELETAL_LOOP,start,g->fade_ms,scratch);
        if (r==HENKA_SUCCESS) r=henka_skeletal_player_set_playing(p,true);
        if (r!=HENKA_SUCCESS) return r;
        next->target=wanted;
    }
    r=sandbox3d_play_session_advance_stride(session,&next->clock,p,source,
        p->incoming?sandbox3d_gait_distance(g,next->target):0.0,scratch);
    if (r==HENKA_SUCCESS) sandbox3d_gait_orient(rig,scratch,next->yaw);
    return r;
}
