#ifndef SANDBOX3D_BILLIARDS_BINDING_H
#define SANDBOX3D_BILLIARDS_BINDING_H
#include <henka/scene_document.h>

/* A single opt-in sixteen-ball table per runtime scene. Indices are the
 * actual billiard numbers (zero is cue); pocket order does not affect score. */
#define SANDBOX3D_BILLIARDS_BALLS 16U
#define SANDBOX3D_BILLIARDS_POCKETS 6U
typedef struct sandbox3d_billiards_binding
{
    henka_scene_document_id table,surface;
    henka_scene_document_id balls[SANDBOX3D_BILLIARDS_BALLS];
    henka_scene_document_id pockets[SANDBOX3D_BILLIARDS_POCKETS];
} sandbox3d_billiards_binding;

typedef struct sandbox3d_billiards_view
{
    bool active,ready,scratch,complete,moving;
    uint32_t pocketed_mask,shots,scratches;
    henka_vec3 cue_position,initial_aim,table_center,table_half_extents;
} sandbox3d_billiards_view;
#endif
