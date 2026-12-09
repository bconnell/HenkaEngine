#include <henka/scene2d_runtime.h>

static bool overlap(const void* a,size_t n,const void* b,size_t m)
{
    const uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n && m && (x<=y ? y-x<n : x-y<m);
}

/* Validate only ranges accessed by this operation. Caller owns valid,
 * stable objects; this is not an arbitrary pointer validity check. */
static bool outputs_disjoint(const henka_animation2d_graph* graph,
    const henka_animation2d_region_binding* bindings,size_t count,
    const void* const* outputs,const size_t* sizes,size_t output_count)
{
    if (!graph || !graph->states || !graph->state_count ||
        graph->state_count>HENKA_ANIMATION2D_MAX_STATES ||
        graph->transition_count>HENKA_ANIMATION2D_MAX_TRANSITIONS ||
        (graph->transition_count && !graph->transitions) || !bindings || !count ||
        count>HENKA_ANIMATION2D_MAX_REGIONS) return false;
    for (size_t i=0U;i<output_count;++i)
    {
        for (size_t j=i+1U;j<output_count;++j)
            if (overlap(outputs[i],sizes[i],outputs[j],sizes[j])) return false;
        if (overlap(outputs[i],sizes[i],graph,sizeof(*graph)) ||
            overlap(outputs[i],sizes[i],graph->states,graph->state_count*sizeof(*graph->states)) ||
            overlap(outputs[i],sizes[i],graph->transitions,graph->transition_count*sizeof(*graph->transitions)) ||
            overlap(outputs[i],sizes[i],bindings,count*sizeof(*bindings))) return false;
        for (size_t j=0U;j<graph->state_count;++j)
        {
            const henka_animation2d_state_def* s=&graph->states[j];
            if (!s->frames || !s->frame_count || s->frame_count>HENKA_SPRITE2D_MAX_FRAMES ||
                overlap(outputs[i],sizes[i],s->frames,s->frame_count*sizeof(*s->frames))) return false;
        }
    }
    return true;
}

static bool region_exists(const henka_animation2d_region_binding* bindings,size_t count,uint64_t id)
{
    size_t lo=0U,hi=count;
    while (lo<hi)
    {
        const size_t mid=lo+(hi-lo)/2U;
        if (bindings[mid].region_id<id) lo=mid+1U; else hi=mid;
    }
    return lo<count && bindings[lo].region_id==id;
}

henka_result henka_scene_seek_sprite2d_animation(henka_scene* scene,henka_entity entity,
    const henka_animation2d_graph* graph,uint64_t state_id,uint64_t ticks,
    const henka_animation2d_region_binding* bindings,size_t count,
    henka_animation2d_state* out_state,henka_sprite2d_sample* out_sample)
{
    henka_animation2d_state candidate;
    henka_sprite2d_sample sample;
    const void* outputs[]={out_state,out_sample};
    const size_t sizes[]={sizeof(*out_state),sizeof(*out_sample)};
    if (!scene || !out_state || !out_sample ||
        !outputs_disjoint(graph,bindings,count,outputs,sizes,2U)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_animation2d_start(graph,state_id,&candidate,&sample);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0U;i<count;++i)
    {
        henka_sprite2d_quad quad;
        if (!bindings[i].region_id || !bindings[i].texture_key ||
            (i && bindings[i-1U].region_id>=bindings[i].region_id) ||
            henka_sprite2d_build_quad(&bindings[i].region,&quad)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i=0U;i<graph->state_count;++i)
        for (size_t j=0U;j<graph->states[i].frame_count;++j)
            if (!region_exists(bindings,count,graph->states[i].frames[j].region_id))
                return HENKA_ERROR_ASSET_SOURCE;
    size_t lo=0U,hi=graph->state_count;
    while (lo<hi)
    {
        const size_t mid=lo+(hi-lo)/2U;
        if (graph->states[mid].id<state_id) lo=mid+1U; else hi=mid;
    }
    const henka_animation2d_state_def* selected=&graph->states[lo];
    r=henka_sprite2d_sample_clip(selected->frames,selected->frame_count,selected->playback,ticks,&sample);
    if (r!=HENKA_SUCCESS) return r;
    candidate.elapsed_ticks=ticks;
    r=henka_scene_apply_sprite2d_sample(scene,entity,&sample,bindings,count);
    if (r==HENKA_SUCCESS) { *out_state=candidate; *out_sample=sample; }
    return r;
}

henka_result henka_scene_start_sprite2d_animation(henka_scene* scene,henka_entity entity,
    const henka_animation2d_graph* graph,uint64_t state_id,
    const henka_animation2d_region_binding* bindings,size_t count,
    henka_animation2d_state* out_state,henka_sprite2d_sample* out_sample)
{
    return henka_scene_seek_sprite2d_animation(scene,entity,graph,state_id,0U,bindings,count,out_state,out_sample);
}

henka_result henka_scene_step_sprite2d_animation(henka_scene* scene,henka_entity entity,
    const henka_animation2d_graph* graph,henka_animation2d_state* state,uint32_t flags,uint64_t delta_ticks,
    const henka_animation2d_region_binding* bindings,size_t count,
    henka_sprite2d_event* scratch,size_t capacity,uint64_t* required_count,henka_animation2d_step_result* out_result)
{
    henka_animation2d_state candidate;
    henka_animation2d_step_result step;
    uint64_t required=0U;
    const size_t touched=capacity<HENKA_SPRITE2D_MAX_EVENTS ? capacity : HENKA_SPRITE2D_MAX_EVENTS;
    const void* outputs[]={state,required_count,out_result,scratch};
    const size_t sizes[]={sizeof(*state),sizeof(*required_count),sizeof(*out_result),touched*sizeof(*scratch)};
    if (!scene || !state || !required_count || !out_result || (!scratch && capacity) ||
        !outputs_disjoint(graph,bindings,count,outputs,sizes,4U)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_animation2d_step(graph,state,flags,delta_ticks,scratch,capacity,&required,&candidate,&step);
    if (r==HENKA_ERROR_LIMIT) { *required_count=required; return r; }
    if (r!=HENKA_SUCCESS) return r;
    r=henka_scene_apply_sprite2d_sample(scene,entity,&step.sample,bindings,count);
    if (r==HENKA_SUCCESS) { *state=candidate; *out_result=step; *required_count=required; }
    return r;
}
