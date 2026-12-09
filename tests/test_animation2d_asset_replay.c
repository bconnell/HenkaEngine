#include <henka/animation2d_asset.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
static bool sample_equal(henka_sprite2d_sample a,henka_sprite2d_sample b)
{
    return a.region_id==b.region_id && a.frame_index==b.frame_index && a.elapsed_ticks==b.elapsed_ticks &&
        a.finished==b.finished && a.reverse==b.reverse;
}
static int replay(void)
{
    const henka_sprite2d_frame frames[]={{1,2},{2,3},{3,4},{4,1},{5,2},{6,3},{7,1},{8,4},{9,2}};
    const henka_animation2d_state_def states[]={{1,frames,3,HENKA_SPRITE2D_LOOP},
        {2,frames+3,3,HENKA_SPRITE2D_ONCE},{3,frames+6,3,HENKA_SPRITE2D_PING_PONG}};
    const henka_animation2d_transition rules[]={{1,2,1,1,0,5,false},{1,3,1,1,0,5,false},
        {1,3,1,2,0,7,false},{2,3,0,0,0,0,true},{3,1,5,4,0,-1,false}};
    const henka_animation2d_graph graph={states,3,rules,5};
    henka_sprite2d_frame df[9]; henka_animation2d_state_def ds[3]; henka_animation2d_transition dr[5];
    const henka_animation2d_asset_storage storage={ds,df,dr,{3,9,5}};
    henka_animation2d_graph decoded;
    unsigned char bytes[380]; size_t size;
    CHECK(henka_animation2d_asset_encode(&graph,bytes,sizeof(bytes),&size)==HENKA_SUCCESS && size==sizeof(bytes));
    CHECK(henka_animation2d_asset_decode(bytes,size,&storage,&decoded)==HENKA_SUCCESS);
    henka_animation2d_state a,b,na,nb;
    henka_sprite2d_sample sa,sb;
    CHECK(henka_animation2d_start(&graph,1,&a,&sa)==HENKA_SUCCESS);
    CHECK(henka_animation2d_start(&decoded,1,&b,&sb)==HENKA_SUCCESS && sample_equal(sa,sb));
    uint32_t random=UINT32_C(20261209);
    unsigned int visited=0,transitions=0,finished=0,reverse=0;
    for (size_t i=0U;i<10000U;++i)
    {
        random=random*UINT32_C(1664525)+UINT32_C(1013904223);
        const uint32_t flags=(random>>24U)&7U;
        const uint64_t ticks=1U+((random>>16U)&15U);
        henka_sprite2d_event ea[16],eb[16]; uint64_t ca,cb;
        henka_animation2d_step_result ra,rb;
        CHECK(henka_animation2d_step(&graph,&a,flags,ticks,ea,16,&ca,&na,&ra)==HENKA_SUCCESS);
        CHECK(henka_animation2d_step(&decoded,&b,flags,ticks,eb,16,&cb,&nb,&rb)==HENKA_SUCCESS);
        CHECK(ca==cb && na.state_id==nb.state_id && na.elapsed_ticks==nb.elapsed_ticks &&
            ra.previous_id==rb.previous_id && ra.current_id==rb.current_id && ra.transitioned==rb.transitioned &&
            sample_equal(ra.entry,rb.entry) && sample_equal(ra.sample,rb.sample));
        for (size_t j=0U;j<(size_t)ca;++j)
            CHECK(ea[j].tick==eb[j].tick && ea[j].region_id==eb[j].region_id && ea[j].frame_index==eb[j].frame_index &&
                ea[j].reverse==eb[j].reverse && ea[j].finished==eb[j].finished);
        a=na; b=nb;
        visited|=1U<<(unsigned int)(a.state_id-1U);
        if (ra.transitioned) ++transitions;
        if (ra.sample.finished) ++finished;
        if (ra.sample.reverse) ++reverse;
    }
    CHECK(visited==7U && transitions>100U && finished>100U && reverse>100U);
    printf("10000 runtime replay steps; %u transitions, %u finished, %u reverse samples\n",transitions,finished,reverse);
    return 0;
}
static henka_sprite2d_frame frames[HENKA_ANIMATION2D_MAX_TOTAL_FRAMES],df[HENKA_ANIMATION2D_MAX_TOTAL_FRAMES];
static henka_animation2d_state_def states[HENKA_ANIMATION2D_MAX_STATES],ds[HENKA_ANIMATION2D_MAX_STATES];
static henka_animation2d_transition rules[HENKA_ANIMATION2D_MAX_TRANSITIONS],dr[HENKA_ANIMATION2D_MAX_TRANSITIONS];
static unsigned char bytes[HENKA_ANIMATION2D_ASSET_MAX_BYTES],again[HENKA_ANIMATION2D_ASSET_MAX_BYTES];
static int maximum(void)
{
    const size_t per=HENKA_ANIMATION2D_MAX_TOTAL_FRAMES/HENKA_ANIMATION2D_MAX_STATES;
    for (size_t i=0U;i<HENKA_ANIMATION2D_MAX_TOTAL_FRAMES;++i) frames[i]=(henka_sprite2d_frame){i+1U,UINT32_MAX};
    for (size_t i=0U;i<HENKA_ANIMATION2D_MAX_STATES;++i)
        states[i]=(henka_animation2d_state_def){i+1U,frames+i*per,per,HENKA_SPRITE2D_PING_PONG};
    for (size_t i=0U;i<HENKA_ANIMATION2D_MAX_TRANSITIONS;++i)
        rules[i]=(henka_animation2d_transition){i%HENKA_ANIMATION2D_MAX_STATES+1U,
            (i+1U)%HENKA_ANIMATION2D_MAX_STATES+1U,UINT64_MAX,0,0,(int32_t)i,false};
    const henka_animation2d_graph graph={states,HENKA_ANIMATION2D_MAX_STATES,rules,HENKA_ANIMATION2D_MAX_TRANSITIONS};
    henka_animation2d_asset_storage storage={ds,df,dr,{HENKA_ANIMATION2D_MAX_STATES,HENKA_ANIMATION2D_MAX_TOTAL_FRAMES,HENKA_ANIMATION2D_MAX_TRANSITIONS}};
    henka_animation2d_graph decoded={0}; size_t n,m;
    CHECK(henka_animation2d_asset_encode(&graph,bytes,sizeof(bytes),&n)==HENKA_SUCCESS && n==sizeof(bytes));
    CHECK(henka_animation2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_SUCCESS);
    CHECK(henka_animation2d_asset_encode(&decoded,again,sizeof(again),&m)==HENKA_SUCCESS && n==m && !memcmp(bytes,again,n));
    storage.capacity.transitions--;
    CHECK(henka_animation2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_ERROR_LIMIT);
    CHECK(henka_animation2d_asset_encode(&decoded,again,sizeof(again),&m)==HENKA_SUCCESS && !memcmp(bytes,again,n));
    printf("maximum asset %zu bytes: exact round trip and capacity rollback\n",n);
    return 0;
}
int main(void) { return replay()!=0 || maximum()!=0; }
