#include "clip_draft.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void)
{
    clip_draft d={{{1,2},{2,3},{3,4}},3,HENKA_SPRITE2D_PING_PONG};
    CHECK(clip_draft_period(&d)==12U && clip_draft_last(&d)==11U);
    CHECK(clip_draft_insert(&d,1,(henka_sprite2d_frame){4,5}));
    CHECK(d.count==4U && d.frames[1].region_id==4U && d.frames[2].region_id==2U);
    CHECK(clip_draft_move(&d,1,3) && d.frames[3].region_id==4U && d.frames[1].region_id==2U);
    CHECK(clip_draft_move(&d,3,1) && d.frames[1].region_id==4U);
    CHECK(clip_draft_erase(&d,1) && d.count==3U && d.frames[1].region_id==2U);
    clip_draft saved; memcpy(&saved,&d,sizeof(d));
    CHECK(!clip_draft_move(&d,0,3) && !clip_draft_insert(&d,0,(henka_sprite2d_frame){0,1}) && !clip_draft_erase(&d,3));
    CHECK(!memcmp(&saved,&d,sizeof(d)));
    uint32_t rng=UINT32_C(20261209);
    for (size_t i=0U;i<10000U;++i)
    {
        rng=rng*UINT32_C(1664525)+UINT32_C(1013904223);
        d.count=1U+rng%CLIP_DRAFT_MAX; d.playback=(henka_sprite2d_playback)(i%3U);
        uint64_t forward=0U;
        for (size_t j=0U;j<d.count;++j)
        {
            rng=rng*UINT32_C(1664525)+UINT32_C(1013904223);
            d.frames[j]=(henka_sprite2d_frame){j+1U,rng ? rng : 1U};
            forward+=d.frames[j].duration_ticks;
        }
        uint64_t expected=forward;
        if (d.playback==HENKA_SPRITE2D_PING_PONG && d.count>2U)
            for (size_t j=1U;j+1U<d.count;++j) expected+=d.frames[j].duration_ticks;
        CHECK(clip_draft_period(&d)==expected);
        if (d.playback!=HENKA_SPRITE2D_ONCE) --expected;
        uint64_t prior=0U;
        for (uint32_t j=0U;j<=CLIP_TIMELINE_STEPS;++j)
        {
            const uint64_t tick=clip_draft_tick(&d,j);
            CHECK(tick>=prior && tick<=expected); prior=tick;
        }
        CHECK(prior==expected && clip_draft_tick(&d,UINT32_MAX)==expected);
    }
    d.count=CLIP_DRAFT_MAX; d.playback=HENKA_SPRITE2D_PING_PONG;
    for (size_t i=0U;i<d.count;++i) d.frames[i]=(henka_sprite2d_frame){i+1U,UINT32_MAX};
    CHECK(clip_draft_period(&d)==UINT64_C(126)*UINT32_MAX);
    CHECK(!clip_draft_insert(&d,0,d.frames[0]));
    d.count=1U; CHECK(!clip_draft_erase(&d,0));
    puts("clip draft: 10000 periods, 10250000 timeline projections, editing and bounds passed");
    return 0;
}
