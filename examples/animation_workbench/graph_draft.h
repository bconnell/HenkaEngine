#ifndef HENKA_ANIMATION_WORKBENCH_GRAPH_DRAFT_H
#define HENKA_ANIMATION_WORKBENCH_GRAPH_DRAFT_H
#include "clip_draft.h"

#define GRAPH_DRAFT_MAX_STATES 16U
#define GRAPH_DRAFT_MAX_RULES 64U
#define GRAPH_DRAFT_MAX_FRAMES (GRAPH_DRAFT_MAX_STATES * CLIP_DRAFT_MAX)
#define GRAPH_DRAFT_MAX_BYTES (24U + 16U*GRAPH_DRAFT_MAX_STATES + 12U*GRAPH_DRAFT_MAX_FRAMES + 40U*GRAPH_DRAFT_MAX_RULES)

typedef struct graph_draft_state { uint64_t id; clip_draft clip; } graph_draft_state;
typedef struct graph_draft {
    graph_draft_state states[GRAPH_DRAFT_MAX_STATES];
    henka_animation2d_transition rules[GRAPH_DRAFT_MAX_RULES];
    size_t count, rule_count;
} graph_draft;

static inline size_t graph_draft_find(const graph_draft* d,uint64_t id)
{
    for (size_t i=0U;i<d->count;++i) if (d->states[i].id==id) return i;
    return d->count;
}
static inline bool graph_draft_rule_valid(const graph_draft* d,const henka_animation2d_transition* r)
{
    const size_t from=graph_draft_find(d,r->from_id);
    return from<d->count && graph_draft_find(d,r->to_id)<d->count && r->from_id!=r->to_id &&
        !(r->required_flags&r->forbidden_flags) &&
        (!r->require_finished || d->states[from].clip.playback==HENKA_SPRITE2D_ONCE);
}
static inline bool graph_draft_valid(const graph_draft* d,uint64_t max_region)
{
    if (!d || !d->count || d->count>GRAPH_DRAFT_MAX_STATES || d->rule_count>GRAPH_DRAFT_MAX_RULES) return false;
    for (size_t i=0U;i<d->count;++i)
    {
        const graph_draft_state* s=&d->states[i];
        if (!s->id || (i && d->states[i-1U].id>=s->id) || !clip_draft_valid(&s->clip)) return false;
        for (size_t j=0U;j<s->clip.count;++j)
            if (s->clip.frames[j].region_id>max_region) return false;
    }
    for (size_t i=0U;i<d->rule_count;++i)
        if (!graph_draft_rule_valid(d,&d->rules[i])) return false;
    return true;
}
/* The view borrows draft storage and caller definitions only during the call. */
static inline void graph_draft_view(const graph_draft* d,henka_animation2d_state_def defs[GRAPH_DRAFT_MAX_STATES],
    henka_animation2d_graph* out)
{
    for (size_t i=0U;i<d->count;++i)
        defs[i]=(henka_animation2d_state_def){d->states[i].id,d->states[i].clip.frames,
            d->states[i].clip.count,d->states[i].clip.playback};
    *out=(henka_animation2d_graph){defs,d->count,d->rules,d->rule_count};
}
static inline bool graph_draft_import(const henka_animation2d_graph* graph,uint64_t max_region,graph_draft* out)
{
    graph_draft candidate={0};
    if (!graph || !out || !graph->states || !graph->state_count || graph->state_count>GRAPH_DRAFT_MAX_STATES ||
        graph->transition_count>GRAPH_DRAFT_MAX_RULES || (graph->transition_count && !graph->transitions)) return false;
    candidate.count=graph->state_count; candidate.rule_count=graph->transition_count;
    for (size_t i=0U;i<candidate.count;++i)
    {
        const henka_animation2d_state_def* src=&graph->states[i];
        graph_draft_state* dst=&candidate.states[i];
        if (!src->frames || !src->frame_count || src->frame_count>CLIP_DRAFT_MAX) return false;
        dst->id=src->id; dst->clip.count=src->frame_count; dst->clip.playback=src->playback;
        memcpy(dst->clip.frames,src->frames,src->frame_count*sizeof(*src->frames));
    }
    if (candidate.rule_count) memcpy(candidate.rules,graph->transitions,candidate.rule_count*sizeof(*graph->transitions));
    if (!graph_draft_valid(&candidate,max_region)) return false;
    *out=candidate; return true;
}
static inline bool graph_draft_duplicate(graph_draft* d,size_t index,uint64_t max_region)
{
    if (!graph_draft_valid(d,max_region) || index>=d->count || d->count==GRAPH_DRAFT_MAX_STATES ||
        d->states[d->count-1U].id==UINT64_MAX) return false;
    d->states[d->count]=d->states[index];
    d->states[d->count].id=d->states[d->count-1U].id+1U; ++d->count; return true;
}
/* Do not silently delete authored transitions. Explicitly remove them first. */
static inline bool graph_draft_remove(graph_draft* d,size_t index,uint64_t max_region)
{
    if (!graph_draft_valid(d,max_region) || index>=d->count || d->count==1U) return false;
    for (size_t i=0U;i<d->rule_count;++i)
        if (d->rules[i].from_id==d->states[index].id || d->rules[i].to_id==d->states[index].id) return false;
    memmove(d->states+index,d->states+index+1U,(d->count-index-1U)*sizeof(d->states[0]));
    --d->count; d->states[d->count]=(graph_draft_state){0}; return true;
}
/* Transition order is semantic: equal priorities choose the earliest rule.
 * Preflight before mutation. The rule is passed by value so it may come from
 * the draft being edited. These operations do not modify any state or clip. */
static inline bool graph_draft_insert_rule(graph_draft* d,size_t index,
    henka_animation2d_transition rule,uint64_t max_region)
{
    if (!graph_draft_valid(d,max_region) || index>d->rule_count || d->rule_count==GRAPH_DRAFT_MAX_RULES ||
        !graph_draft_rule_valid(d,&rule)) return false;
    memmove(d->rules+index+1U,d->rules+index,(d->rule_count-index)*sizeof(rule));
    d->rules[index]=rule;
    ++d->rule_count;
    return true;
}
static inline bool graph_draft_replace_rule(graph_draft* d,size_t index,
    henka_animation2d_transition rule,uint64_t max_region)
{
    if (!graph_draft_valid(d,max_region) || index>=d->rule_count || !graph_draft_rule_valid(d,&rule)) return false;
    d->rules[index]=rule;
    return true;
}
static inline bool graph_draft_erase_rule(graph_draft* d,size_t index,uint64_t max_region)
{
    if (!graph_draft_valid(d,max_region) || index>=d->rule_count) return false;
    memmove(d->rules+index,d->rules+index+1U,(d->rule_count-index-1U)*sizeof(d->rules[0]));
    --d->rule_count;
    d->rules[d->rule_count]=(henka_animation2d_transition){0};
    return true;
}
static inline bool graph_draft_move_rule(graph_draft* d,size_t from,size_t to,uint64_t max_region)
{
    if (!graph_draft_valid(d,max_region) || from>=d->rule_count || to>=d->rule_count) return false;
    const henka_animation2d_transition rule=d->rules[from];
    if (from<to) memmove(d->rules+from,d->rules+from+1U,(to-from)*sizeof(rule));
    else if (from>to) memmove(d->rules+to+1U,d->rules+to,(from-to)*sizeof(rule));
    d->rules[to]=rule;
    return true;
}
#endif
