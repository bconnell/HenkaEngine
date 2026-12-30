#ifndef SANDBOX3D_FOOSBALL_RULES_H
#define SANDBOX3D_FOOSBALL_RULES_H
#include <henka/physics.h>
#include <henka/scene.h>

/* Native 3D table practice. The linked render actors and physics bodies share
 * the fixed-step publication transaction. Geometry is supplied by the
 * authored scene binding; no private project IDs or assumed table dimensions. */
enum { SANDBOX3D_FOOS_ROWS=8, SANDBOX3D_FOOS_FIGURES=22,
    SANDBOX3D_FOOS_ACTORS=38, SANDBOX3D_FOOS_BOXES=9 };
typedef struct sandbox3d_foos_actor
{
    henka_entity entity;
    henka_transform initial;
    henka_vec3 half; /* mesh half extents about its pivot, in metres */
} sandbox3d_foos_actor;
typedef struct sandbox3d_foos_layout
{
    henka_scene* scene;
    henka_vec3 surface; /* world-space field center, top Y */
    henka_vec2 half;
    /* 0 surface, 1 left, 2 right, 3/4 near end, 5/6 far end,
       7/8 goal volumes. Bounds are actual world-space box geometry. */
    henka_bounds boxes[SANDBOX3D_FOOS_BOXES];
    sandbox3d_foos_actor ball;
    float radius,mass;
    /* Each row: shaft, handle and its figures, in conventional 1-2-3-5-5-3-2-1 order. */
    sandbox3d_foos_actor actors[SANDBOX3D_FOOS_ACTORS];
} sandbox3d_foos_layout;
typedef struct sandbox3d_foos_rules
{
    sandbox3d_foos_layout layout;
    henka_physics_world* world;
    henka_physics_body_id ball,goals[2],actors[SANDBOX3D_FOOS_ACTORS];
    float minimum[SANDBOX3D_FOOS_ROWS],maximum[SANDBOX3D_FOOS_ROWS];
    uint32_t scores[2];
    bool awaiting_serve;
    bool yielded;
} sandbox3d_foos_rules;
typedef struct sandbox3d_foos_state
{
    henka_transform ball;
    henka_vec3 ball_velocity,ball_angular;
    float shifts[SANDBOX3D_FOOS_ROWS],angles[SANDBOX3D_FOOS_ROWS];
    uint32_t scores[2];
    bool awaiting_serve,yielded;
} sandbox3d_foos_state;
henka_result sandbox3d_foos_rules_create(const sandbox3d_foos_layout* layout,sandbox3d_foos_rules* rules);
void sandbox3d_foos_rules_destroy(sandbox3d_foos_rules* rules);
henka_result sandbox3d_foos_rules_tick(sandbox3d_foos_rules* rules,unsigned row,henka_vec2 input);
henka_result sandbox3d_foos_rules_serve(sandbox3d_foos_rules* rules);
henka_result sandbox3d_foos_rules_reset(sandbox3d_foos_rules* rules);
/* Rehydrate only a newly constructed private Play candidate. On failure
 * the caller must retire that candidate; no live scene is replaced. */
henka_result sandbox3d_foos_rules_restore(sandbox3d_foos_rules* rules,const sandbox3d_foos_state* state);
henka_result sandbox3d_foos_rules_get_state(const sandbox3d_foos_rules* rules,sandbox3d_foos_state* out);
unsigned sandbox3d_foos_row_first(unsigned row);
unsigned sandbox3d_foos_row_parts(unsigned row);
#endif
