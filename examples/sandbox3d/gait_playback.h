#ifndef SANDBOX3D_GAIT_PLAYBACK_H
#define SANDBOX3D_GAIT_PLAYBACK_H

#include "play_session.h"
#include "gait_profile.h"

typedef struct sandbox3d_gait_state
{
    sandbox3d_stride_clock clock;
    double heading;
    double yaw;
    /* Significant signed heading changes may arrive before an existing
     * non-turn fade can accept another clip transition. */
    double deferred_turn;
    bool has_heading;
    size_t target;
} sandbox3d_gait_state;

/* Internal fixed tick for a validated, immutable clip set. Caller passes
 * candidate copies and commits only after the geometry batch succeeds. */
henka_result sandbox3d_gait_prepare(const sandbox3d_play_session* session,henka_scene* scene,
    henka_entity entity,const henka_skeleton* rig,const sandbox3d_gait_profile* g,
    henka_skeletal_clip* const* clips,size_t slot,sandbox3d_gait_state* next,
    henka_skeletal_player* p,henka_skeleton_pose* scratch);

#endif
