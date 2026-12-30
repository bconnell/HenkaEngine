#include "../examples/sandbox3d/air_hockey_rules.h"
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"air hockey rules line %d: %s\n",__LINE__,#x);return 1;} } while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static sandbox3d_air_hockey_layout fixture(void)
{
    sandbox3d_air_hockey_layout l={0};l.half=(henka_vec2){.55f,.9f};
    for(unsigned i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i)l.ids[i]=20U+i;
    l.radius[0]=.04f;l.radius[1]=l.radius[2]=.075f;
    l.center[0]=(henka_vec2){0,0};l.center[1]=(henka_vec2){0,.60f};l.center[2]=(henka_vec2){0,-.60f};
    l.center[3]=(henka_vec2){-.575f,0};l.center[4]=(henka_vec2){.575f,0};
    l.box_half[0]=l.box_half[1]=(henka_vec2){.025f,.925f};
    for(unsigned i=0;i<4;++i){
        l.center[5+i]=(henka_vec2){(i%2?1.f:-1.f)*.375f,(i<2?-1.f:1.f)*.925f};
        l.box_half[2+i]=(henka_vec2){.175f,.025f};
    }
    l.center[9]=(henka_vec2){0,-.98f};l.center[10]=(henka_vec2){0,.98f};
    l.box_half[6]=l.box_half[7]=(henka_vec2){.20f,.08f};return l;
}
static int test_rules(void)
{
    const size_t before=henka_memory_get_allocation_count();
    sandbox3d_air_hockey_layout l=fixture(),bad=l;sandbox3d_air_hockey_rules r={0};
    bad.ids[10]=bad.ids[9];CHECK(sandbox3d_air_hockey_rules_create(&bad,&r)!=HENKA_SUCCESS);
    CHECK(henka_memory_get_allocation_count()==before);
    OK(sandbox3d_air_hockey_rules_create(&l,&r));
    CHECK(r.world->body_count==11);
    for(unsigned i=0;i<60;++i){
        OK(sandbox3d_air_hockey_rules_prepare_tick(&r,(henka_vec2){1,0}));
        CHECK(sandbox3d_air_hockey_rules_body(r.world,l.ids[1])->position.x/100.f<=l.half.x-l.radius[1]+.0001f);
        sandbox3d_air_hockey_rules_commit(&r);
    }
    CHECK(fabsf(sandbox3d_air_hockey_rules_body(r.world,l.ids[1])->position.x/100.f-(l.half.x-l.radius[1]))<.001f);
    const uint64_t tick=r.world->tick;
    OK(sandbox3d_air_hockey_rules_prepare_tick(&r,(henka_vec2){-1,0}));
    CHECK(r.world->tick==tick&&r.candidate->tick>tick);
    sandbox3d_air_hockey_rules_discard(&r);CHECK(r.world->tick==tick);
    OK(sandbox3d_air_hockey_rules_prepare_reset(&r));sandbox3d_air_hockey_rules_commit(&r);
    bool moved=false;
    for(unsigned i=0;i<40;++i){
        OK(sandbox3d_air_hockey_rules_prepare_tick(&r,(henka_vec2){0,-1}));
        sandbox3d_air_hockey_rules_commit(&r);
        if(fabsf(sandbox3d_air_hockey_rules_body(r.world,l.ids[0])->velocity.y)>10.f)moved=true;
    }
    CHECK(moved); /* Contact-driven strike, not a button changing score. */
    OK(sandbox3d_air_hockey_rules_prepare_reset(&r));sandbox3d_air_hockey_rules_commit(&r);
    henka_world2d_body* puck=sandbox3d_air_hockey_rules_body(r.world,l.ids[0]);
    puck->position=(henka_vec2){0,-82.f};puck->velocity=(henka_vec2){0,-200.f};
    for(unsigned i=0;i<12;++i){
        OK(sandbox3d_air_hockey_rules_prepare_tick(&r,(henka_vec2){0,0}));
        sandbox3d_air_hockey_rules_commit(&r);
    }
    CHECK(r.player_score==1&&r.opponent_score==0);
    puck=sandbox3d_air_hockey_rules_body(r.world,l.ids[0]);
    CHECK(fabsf(puck->position.y)<5.f);
    puck->position=(henka_vec2){30.f,82.f};puck->velocity=(henka_vec2){0,200.f};
    for(unsigned i=0;i<8;++i){OK(sandbox3d_air_hockey_rules_prepare_tick(&r,(henka_vec2){0,0}));sandbox3d_air_hockey_rules_commit(&r);}
    CHECK(r.player_score==1&&r.opponent_score==0); /* end rail, not goal */
    OK(sandbox3d_air_hockey_rules_prepare_reset(&r));
    CHECK(r.player_score==1&&r.pending_player_score==0);
    sandbox3d_air_hockey_rules_commit(&r);CHECK(r.player_score==0&&r.opponent_score==0);
    CHECK(sandbox3d_air_hockey_rules_prepare_tick(&r,(henka_vec2){NAN,0})!=HENKA_SUCCESS);
    /* Deterministic extended practice: corners, reversals, center-line
     * constraint and repeated rounds. Each stage uses the actual solver. */
    const henka_vec2 commands[]={{0,-1},{1,-1},{-1,-1},{1,0},{0,1},{-1,1},{-1,0},{0,0}};
    for(unsigned i=0;i<2400;++i)
    {
        if(i%300U==0U){OK(sandbox3d_air_hockey_rules_prepare_reset(&r));sandbox3d_air_hockey_rules_commit(&r);}
        OK(sandbox3d_air_hockey_rules_prepare_tick(&r,commands[(i/19U)%8U]));
        sandbox3d_air_hockey_rules_commit(&r);
        const henka_world2d_body* human=sandbox3d_air_hockey_rules_body(r.world,l.ids[1]);
        CHECK(human&&human->position.y>=100.f*l.radius[1]-.001f);
    }
    printf("Extended native practice: 2400 ticks, actual legal paddle motion and repeated reset.\n");

    sandbox3d_air_hockey_rules_destroy(&r);CHECK(henka_memory_get_allocation_count()==before);
    puts("Air hockey: native 2D contacts, bounded input, goals, discard, reset, ownership PASS");return 0;
}
static int test_held_center_line(void)
{
    const size_t before=henka_memory_get_allocation_count();
    sandbox3d_air_hockey_layout l=fixture();
    l.half=(henka_vec2){.495f,.84f};
    l.radius[0]=.041f;l.radius[1]=l.radius[2]=.078f;
    l.center[3].x=-.53f;l.center[4].x=.53f;
    l.box_half[0]=l.box_half[1]=(henka_vec2){.035f,.91f};
    for(unsigned i=0;i<4;++i)
    {
        l.center[5U+i]=(henka_vec2){(i%2?1.f:-1.f)*.3375f,(i<2?-1.f:1.f)*.875f};
        l.box_half[2U+i]=(henka_vec2){.1575f,.035f};
    }
    l.center[9].y=-.91f;l.center[10].y=.91f;
    l.box_half[6]=l.box_half[7]=(henka_vec2){.18f,.07f};
    sandbox3d_air_hockey_rules r={0};OK(sandbox3d_air_hockey_rules_create(&l,&r));
    for(unsigned i=0;i<600U;++i)
    {
        OK(sandbox3d_air_hockey_rules_prepare_tick(&r,(henka_vec2){0,-1}));
        sandbox3d_air_hockey_rules_commit(&r);
    }
    /* This exact physical layout previously reproduced a rejected solver
     * tick during a sustained strike in graphical Play. */
    OK(sandbox3d_air_hockey_rules_prepare_reset(&r));sandbox3d_air_hockey_rules_commit(&r);
    uint32_t seed=42U;henka_vec2 direction={0,-1};
    for(unsigned i=0;i<4000U;++i)
    {
        if(i%25U==0U)
        {
            seed=seed*1664525U+1013904223U;direction.x=(float)((int)(seed%3U)-1);
            seed=seed*1664525U+1013904223U;direction.y=(float)((int)(seed%3U)-1);
        }
        OK(sandbox3d_air_hockey_rules_prepare_tick(&r,direction));
        sandbox3d_air_hockey_rules_commit(&r);
    }
    sandbox3d_air_hockey_rules_destroy(&r);CHECK(henka_memory_get_allocation_count()==before);
    return 0;
}
int main(void){return test_rules()||test_held_center_line();}
