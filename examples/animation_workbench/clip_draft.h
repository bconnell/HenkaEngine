#ifndef HENKA_ANIMATION_WORKBENCH_CLIP_DRAFT_H
#define HENKA_ANIMATION_WORKBENCH_CLIP_DRAFT_H
#include <henka/scene2d_runtime.h>
#include <string.h>

#define CLIP_DRAFT_MAX 64U
#define CLIP_TIMELINE_STEPS 1024U

typedef struct clip_draft {
    henka_sprite2d_frame frames[CLIP_DRAFT_MAX];
    size_t count;
    henka_sprite2d_playback playback;
} clip_draft;

static inline bool clip_draft_valid(const clip_draft* d)
{
    if (!d || !d->count || d->count>CLIP_DRAFT_MAX ||
        (d->playback!=HENKA_SPRITE2D_ONCE && d->playback!=HENKA_SPRITE2D_LOOP &&
         d->playback!=HENKA_SPRITE2D_PING_PONG)) return false;
    for (size_t i=0U;i<d->count;++i)
        if (!d->frames[i].region_id || !d->frames[i].duration_ticks) return false;
    return true;
}
static inline uint64_t clip_draft_period(const clip_draft* d)
{
    uint64_t ticks=0U;
    if (!clip_draft_valid(d)) return 0U;
    for (size_t i=0U;i<d->count;++i) ticks+=d->frames[i].duration_ticks;
    if (d->playback==HENKA_SPRITE2D_PING_PONG && d->count>2U)
        ticks+=ticks-d->frames[0].duration_ticks-d->frames[d->count-1U].duration_ticks;
    return ticks;
}
static inline uint64_t clip_draft_last(const clip_draft* d)
{
    const uint64_t period=clip_draft_period(d);
    return period && d->playback!=HENKA_SPRITE2D_ONCE ? period-1U : period;
}
static inline uint64_t clip_draft_tick(const clip_draft* d,uint32_t step)
{
    const uint64_t last=clip_draft_last(d);
    if (step>CLIP_TIMELINE_STEPS) step=CLIP_TIMELINE_STEPS;
    return last*step/CLIP_TIMELINE_STEPS;
}
static inline bool clip_draft_insert(clip_draft* d,size_t index,henka_sprite2d_frame frame)
{
    if (!clip_draft_valid(d) || index>d->count || d->count==CLIP_DRAFT_MAX ||
        !frame.region_id || !frame.duration_ticks) return false;
    memmove(d->frames+index+1U,d->frames+index,(d->count-index)*sizeof(frame));
    d->frames[index]=frame; ++d->count; return true;
}
static inline bool clip_draft_erase(clip_draft* d,size_t index)
{
    if (!clip_draft_valid(d) || index>=d->count || d->count==1U) return false;
    memmove(d->frames+index,d->frames+index+1U,(d->count-index-1U)*sizeof(d->frames[0]));
    --d->count; d->frames[d->count]=(henka_sprite2d_frame){0}; return true;
}
static inline bool clip_draft_move(clip_draft* d,size_t from,size_t to)
{
    if (!clip_draft_valid(d) || from>=d->count || to>=d->count) return false;
    const henka_sprite2d_frame frame=d->frames[from];
    if (from<to) memmove(d->frames+from,d->frames+from+1U,(to-from)*sizeof(frame));
    else if (from>to) memmove(d->frames+to+1U,d->frames+to,(from-to)*sizeof(frame));
    d->frames[to]=frame; return true;
}
#endif
