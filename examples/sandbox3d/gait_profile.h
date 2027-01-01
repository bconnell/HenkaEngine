#ifndef SANDBOX3D_GAIT_PROFILE_H
#define SANDBOX3D_GAIT_PROFILE_H
#include <henka/skeletal_player.h>
#include <math.h>

/* Explicit per-actor binding. Slots are zero based, speeds are world
 * units per second, distances are world units per full cycle. A signed
 * heading change selects one of the two authored turns. */
typedef struct sandbox3d_gait_profile
{
    size_t idle,walk,run,left_turn,right_turn,stop;
    double walk_distance,run_distance,stationary_speed,run_speed,turn_radians;
    uint32_t fade_ms;
} sandbox3d_gait_profile;

static inline bool sandbox3d_gait_uses(const sandbox3d_gait_profile* g,size_t slot)
{
    return g->fade_ms && (slot==g->idle || slot==g->walk || slot==g->run ||
        slot==g->left_turn || slot==g->right_turn || slot==g->stop);
}

static inline henka_result sandbox3d_validate_gait(const sandbox3d_gait_profile* g,
    henka_skeletal_clip* const* clips,size_t count)
{
    if (!g || !g->fade_ms || !clips || !isfinite(g->walk_distance) || g->walk_distance<=0.0 ||
        !isfinite(g->run_distance) || g->run_distance<=0.0 ||
        !isfinite(g->stationary_speed) || g->stationary_speed<0.0 ||
        !isfinite(g->run_speed) || g->run_speed<=g->stationary_speed ||
        !isfinite(g->turn_radians) || g->turn_radians<=0.0 || g->turn_radians>acos(-1.0))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t slots[]={g->idle,g->walk,g->run,g->left_turn,g->right_turn,g->stop};
    for (size_t j=0U;j<sizeof(slots)/sizeof(slots[0]);++j)
    {
        if (slots[j]>=count || !clips[slots[j]]) return HENKA_ERROR_ASSET_SOURCE;
        for (size_t n=0U;n<j;++n)
            if (slots[n]==slots[j]) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}
#endif
