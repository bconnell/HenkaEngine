#ifndef SANDBOX3D_AIR_HOCKEY_BINDING_H
#define SANDBOX3D_AIR_HOCKEY_BINDING_H
#include <henka/scene_document.h>
#include "air_hockey_rules.h"

/* The interactive playing surface defines table width/depth. Every
 * physics representation is bound to a distinct actual authored object. */
typedef struct sandbox3d_air_hockey_binding
{
    henka_scene_document_id table;
    henka_scene_document_id bodies[SANDBOX3D_AIR_HOCKEY_BODIES];
} sandbox3d_air_hockey_binding;
typedef struct sandbox3d_air_hockey_view
{
    bool active;
    uint32_t player_score,opponent_score;
    henka_vec3 table_center,table_half_extents,puck_position,player_position,opponent_position;
    henka_vec2 puck_velocity;
} sandbox3d_air_hockey_view;
#endif
