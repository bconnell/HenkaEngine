#ifndef SANDBOX3D_AIR_HOCKEY_RULES_H
#define SANDBOX3D_AIR_HOCKEY_RULES_H
#include <henka/physics2d_world.h>

/* Horizontal air-cushion table coordinates are metres, X/Z projected to
 * the existing 2D world's X/Y. Slot zero is puck; 1 human (+Y half);
 * 2 opponent (-Y half); 3..8 rails, 9..10 goals at -Y and +Y. */
/* The shared 2D solver uses centimetres internally: metric inertia would
 * exceed its validated inverse-inertia range for a real lightweight puck.
 * Explicit unit conversion preserves mass, force and physical dimensions. */
#define SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE 100.0f
enum { SANDBOX3D_AIR_HOCKEY_MOVERS=3, SANDBOX3D_AIR_HOCKEY_RAILS=6,
    SANDBOX3D_AIR_HOCKEY_GOALS=2, SANDBOX3D_AIR_HOCKEY_BODIES=11 };
typedef struct sandbox3d_air_hockey_layout
{
    uint64_t ids[SANDBOX3D_AIR_HOCKEY_BODIES];
    henka_vec2 half;
    henka_vec2 center[SANDBOX3D_AIR_HOCKEY_BODIES];
    henka_vec2 box_half[SANDBOX3D_AIR_HOCKEY_RAILS+SANDBOX3D_AIR_HOCKEY_GOALS];
    float radius[SANDBOX3D_AIR_HOCKEY_MOVERS];
} sandbox3d_air_hockey_layout;
typedef struct sandbox3d_air_hockey_rules
{
    sandbox3d_air_hockey_layout layout;
    henka_world2d_config config;
    henka_world2d* world;
    henka_world2d* candidate;
    henka_world2d* scratch;
    uint32_t player_score,opponent_score,pending_player_score,pending_opponent_score;
    bool prepared;
} sandbox3d_air_hockey_rules;

/* Prepare a transactional candidate, then commit only once its rendered
 * scene transforms have been validated and applied. */
henka_result sandbox3d_air_hockey_rules_create(const sandbox3d_air_hockey_layout* layout,
    sandbox3d_air_hockey_rules* rules);
void sandbox3d_air_hockey_rules_destroy(sandbox3d_air_hockey_rules* rules);
henka_result sandbox3d_air_hockey_rules_prepare_tick(sandbox3d_air_hockey_rules* rules,
    henka_vec2 direction);
henka_result sandbox3d_air_hockey_rules_prepare_reset(sandbox3d_air_hockey_rules* rules);
void sandbox3d_air_hockey_rules_commit(sandbox3d_air_hockey_rules* rules);
void sandbox3d_air_hockey_rules_discard(sandbox3d_air_hockey_rules* rules);
henka_world2d_body* sandbox3d_air_hockey_rules_body(henka_world2d* world,uint64_t id);
#endif
