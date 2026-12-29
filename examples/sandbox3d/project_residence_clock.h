#ifndef SANDBOX3D_PROJECT_RESIDENCE_CLOCK_H
#define SANDBOX3D_PROJECT_RESIDENCE_CLOCK_H

#include "project_routes.h"
#include <henka/time.h>

/* One transient monotonic anchor. Accumulated scene residence has exactly
 * one authority: the explicitly reserved typed project State record. */
typedef struct sandbox3d_project_residence_clock
{
    uint64_t last_sample;
    bool anchored;
} sandbox3d_project_residence_clock;

static inline henka_result sandbox3d_project_residence_prepare(const sandbox3d_runtime_scene* scene,
    henka_script_state_store* state)
{
    if(!scene || !scene->clock_key)return HENKA_SUCCESS;
    uint64_t elapsed=0U;bool present=false;
    henka_result result=henka_script_state_store_get_host_time_ns(state,scene->clock_identity,scene->clock_key,&elapsed,&present);
    if(result==HENKA_SUCCESS && !present)
        result=henka_script_state_store_set_host_time_ns(state,scene->clock_identity,scene->clock_key,0U);
    return result;
}

static inline void sandbox3d_project_residence_pause(sandbox3d_project_residence_clock* clock)
{
    *clock=(sandbox3d_project_residence_clock){0}; /* no elapsed while inactive */
}

/* The supplied timestamp is one sample of the existing monotonic source.
 * Tests may supply exact synthetic monotonic samples; no wall time is read
 * by this arithmetic. Existing records are updated allocation-free. At a
 * committed route boundary the candidate mirror receives the same final
 * source value, never a second accumulating clock. */
static inline henka_result sandbox3d_project_residence_sample(sandbox3d_project_residence_clock* clock,
    const sandbox3d_runtime_scene* scene,henka_script_state_store* state,uint64_t now,
    henka_script_state_store* mirror)
{
    if(!clock)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!scene || !scene->clock_key){sandbox3d_project_residence_pause(clock);return HENKA_SUCCESS;}
    if(!state || state==mirror)return HENKA_ERROR_INVALID_ARGUMENT;
    uint64_t previous=0U;bool present=false;
    henka_result result=henka_script_state_store_get_host_time_ns(state,scene->clock_identity,scene->clock_key,&previous,&present);
    if(result!=HENKA_SUCCESS || !present)return result==HENKA_SUCCESS?HENKA_ERROR_INVALID_STATE:result;
    if(!clock->anchored)
    {
        if(mirror)return HENKA_ERROR_INVALID_STATE;
        clock->anchored=true;clock->last_sample=now;return HENKA_SUCCESS;
    }
    if(now<clock->last_sample)return HENKA_ERROR_INVALID_STATE;
    const uint64_t delta=now-clock->last_sample;
    if(delta>UINT64_MAX-previous)return HENKA_ERROR_NUMERIC_RANGE;
    const uint64_t next=previous+delta;
    if(mirror)
    {
        uint64_t mirrored=0U;
        result=henka_script_state_store_get_host_time_ns(mirror,scene->clock_identity,scene->clock_key,&mirrored,&present);
        if(result!=HENKA_SUCCESS || !present || mirrored>previous)
            return result==HENKA_SUCCESS?HENKA_ERROR_INVALID_STATE:result;
        result=henka_script_state_store_set_host_time_ns(mirror,scene->clock_identity,scene->clock_key,next);
    }
    if(result==HENKA_SUCCESS)result=henka_script_state_store_set_host_time_ns(state,scene->clock_identity,scene->clock_key,next);
    if(result==HENKA_SUCCESS)clock->last_sample=now;
    return result;
}

static inline henka_result sandbox3d_project_residence_now(sandbox3d_project_residence_clock* clock,
    const sandbox3d_runtime_scene* scene,henka_script_state_store* state,henka_script_state_store* mirror)
{
    if(!scene || !scene->clock_key){sandbox3d_project_residence_pause(clock);return HENKA_SUCCESS;}
    uint64_t now=0U;
    const henka_result result=henka_time_monotonic_now_ns(&now);
    return result==HENKA_SUCCESS?sandbox3d_project_residence_sample(clock,scene,state,now,mirror):result;
}

#endif
