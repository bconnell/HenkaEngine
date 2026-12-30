#ifndef SANDBOX3D_FOOSBALL_BINDING_H
#define SANDBOX3D_FOOSBALL_BINDING_H
#include <henka/scene_document.h>
#include "foosball_rules.h"
enum { SANDBOX3D_FOOS_BINDING_IDS=2+8+SANDBOX3D_FOOS_ACTORS };
typedef struct sandbox3d_foosball_binding
{
    henka_scene_document_id table,ball;
    henka_scene_document_id boxes[8]; /* six real rails, then two invisible goals */
    henka_scene_document_id actors[SANDBOX3D_FOOS_ACTORS];
} sandbox3d_foosball_binding;
typedef struct sandbox3d_foosball_view
{
    bool active;
    unsigned row;
    henka_vec3 table_center,table_half_extents;
    sandbox3d_foos_state state;
} sandbox3d_foosball_view;
static inline henka_scene_document_id sandbox3d_foosball_binding_id(const sandbox3d_foosball_binding* b,size_t i)
{
    return !i?b->table:i==1U?b->ball:i<10U?b->boxes[i-2U]:b->actors[i-10U];
}
#endif
