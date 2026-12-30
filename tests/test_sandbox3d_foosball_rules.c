#include "../examples/sandbox3d/foosball_rules.h"
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define CHECK(x) do { if(!(x)){fprintf(stderr,"foosball rule test line %d: %s\n",__LINE__,#x);return 1;} }while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static const unsigned counts[]={1U,2U,3U,5U,5U,3U,2U,1U};
static const bool far_handles[]={false,false,true,false,true,false,true,true};
static const float spacing[]={0.f,.32f,.26f,.16f,.16f,.26f,.32f,0.f};
static henka_vec3 add(henka_vec3 a,henka_vec3 b){return (henka_vec3){a.x+b.x,a.y+b.y,a.z+b.z};}
static henka_bounds bounds(henka_vec3 origin,henka_vec3 center,henka_vec3 half)
{return (henka_bounds){add(origin,center),half};}
static bool add_actor(henka_scene* scene,sandbox3d_foos_actor* actor,henka_vec3 p,henka_vec3 half,henka_quat q)
{
    actor->entity=henka_scene_create_entity_named(scene,"Linked table fixture");
    actor->initial=henka_transform_identity();actor->initial.position=p;actor->initial.rotation=q;actor->half=half;
    return actor->entity!=HENKA_INVALID_ENTITY&&henka_scene_set_entity_transform(scene,actor->entity,actor->initial)==HENKA_SUCCESS;
}
static bool layout(henka_scene* scene,henka_vec3 o,sandbox3d_foos_layout* out)
{
    sandbox3d_foos_layout l={0};l.scene=scene;l.surface=o;l.half=(henka_vec2){.495f,.84f};
    l.boxes[0]=bounds(o,(henka_vec3){0,-.01f,0},(henka_vec3){.495f,.01f,.84f});
    l.boxes[1]=bounds(o,(henka_vec3){-.515f,.028f,0},(henka_vec3){.035f,.07f,.91f});
    l.boxes[2]=bounds(o,(henka_vec3){.515f,.028f,0},(henka_vec3){.035f,.07f,.91f});
    for(unsigned side=0;side<2;++side)
    {
        const float sign=side?1.f:-1.f;
        l.boxes[3U+side*2U]=bounds(o,(henka_vec3){-.325f,.043f,sign*.875f},(henka_vec3){.17f,.07f,.035f});
        l.boxes[4U+side*2U]=bounds(o,(henka_vec3){.325f,.043f,sign*.875f},(henka_vec3){.17f,.07f,.035f});
        l.boxes[7U+side]=bounds(o,(henka_vec3){0,.045f,sign*.88f},(henka_vec3){.155f,.08f,.04f});
    }
    l.mass=.022f;l.radius=.0175f;
    if(!add_actor(scene,&l.ball,add(o,(henka_vec3){0,l.radius,0}),
        (henka_vec3){l.radius,l.radius,l.radius},henka_quat_identity()))return false;
    for(unsigned row=0;row<SANDBOX3D_FOOS_ROWS;++row)
    {
        unsigned i=sandbox3d_foos_row_first(row);const float z=-.73f+.208f*(float)row;
        const henka_quat q=henka_quat_from_axis_angle((henka_vec3){0,0,1},1.57079632679f);
        if(!add_actor(scene,&l.actors[i],add(o,(henka_vec3){0,.098f,z}),(henka_vec3){.79f,.0105f,.0105f},q)||
           !add_actor(scene,&l.actors[i+1U],add(o,(henka_vec3){far_handles[row]?.735f:-.735f,.098f,z}),
             (henka_vec3){.062f,.024f,.024f},q))return false;
        for(unsigned j=0;j<counts[row];++j)
        {
            const float x=((float)j-((float)counts[row]-1.f)*.5f)*spacing[row];
            if(!add_actor(scene,&l.actors[i+2U+j],add(o,(henka_vec3){x,.098f,z}),
                (henka_vec3){.03f,.09f,.027f},henka_quat_identity()))return false;
        }
    }
    *out=l;return true;
}
static int trial(henka_vec3 origin)
{
    henka_scene* scene=NULL;OK(henka_scene_create(&scene));sandbox3d_foos_layout l;
    CHECK(layout(scene,origin,&l));sandbox3d_foos_rules r={0};sandbox3d_foos_layout bad=l;
    bad.actors[1].entity=bad.actors[0].entity;
    CHECK(sandbox3d_foos_rules_create(&bad,&r)==HENKA_ERROR_INVALID_ARGUMENT&&!r.world);
    bad=l;bad.boxes[7].extents.x+=.05f;CHECK(sandbox3d_foos_rules_create(&bad,&r)==HENKA_ERROR_INVALID_ARGUMENT&&!r.world);
    for(unsigned i=1U;i<=6U;++i)
    {
        bad=l;bad.boxes[i].center.y=l.surface.y+.07f;bad.boxes[i].extents.y=.005f;
        CHECK(sandbox3d_foos_rules_create(&bad,&r)==HENKA_ERROR_INVALID_ARGUMENT&&!r.world);
        bad=l;bad.boxes[i].center.y=l.surface.y;bad.boxes[i].extents.y=.005f;
        CHECK(sandbox3d_foos_rules_create(&bad,&r)==HENKA_ERROR_INVALID_ARGUMENT&&!r.world);
    }
    OK(sandbox3d_foos_rules_create(&l,&r));CHECK(henka_physics_world_get_body_count(r.world)==48U);
    CHECK(sandbox3d_foos_rules_serve(&r)==HENKA_SUCCESS);
    CHECK(sandbox3d_foos_rules_serve(&r)==HENKA_ERROR_INVALID_STATE);
    bool strike=false;
    for(unsigned tick=0;tick<80;++tick)
    {
        sandbox3d_foos_state s;OK(sandbox3d_foos_rules_get_state(&r,&s));
        const float rel=s.ball.position.z-l.actors[sandbox3d_foos_row_first(3)].initial.position.z;
        const float theta=rel<.063f&&rel>.033f?-1.f:0.f;
        const henka_result result=sandbox3d_foos_rules_tick(&r,3,(henka_vec2){0,theta});
        if(result!=HENKA_SUCCESS){fprintf(stderr,"tick %u result %d relative %.7g\n",tick,result,(double)rel);return 2;}
        OK(sandbox3d_foos_rules_get_state(&r,&s));
        if(s.ball_velocity.z>.3f)
        {
            strike=true;printf("origin %.4f,%.4f,%.4f real strike at tick %u vz %.6f\n",
               (double)origin.x,(double)origin.y,(double)origin.z,tick,(double)s.ball_velocity.z);break;
        }
    }
    CHECK(strike);OK(sandbox3d_foos_rules_reset(&r));
    OK(sandbox3d_foos_rules_serve(&r));
    /* Neutral ball fixture isolates all linked motor travel and publication. */
    OK(henka_physics_body_set_linear_velocity(r.world,r.ball,(henka_vec3){0}));
    for(unsigned row=0;row<8U;++row)
    {
        for(unsigned pass=0;pass<2U;++pass)
        {
            for(unsigned k=0;k<42U;++k)OK(sandbox3d_foos_rules_tick(&r,row,(henka_vec2){pass?-1.f:1.f,k<10U?(pass?-1.f:1.f):0.f}));
            sandbox3d_foos_state s;OK(sandbox3d_foos_rules_get_state(&r,&s));
            CHECK(fabsf(s.shifts[row]-(pass?r.minimum[row]:r.maximum[row]))<.00001f);
            const unsigned first=sandbox3d_foos_row_first(row);
            for(unsigned j=first;j<first+sandbox3d_foos_row_parts(row);++j)
            {
                henka_transform actual;OK(henka_scene_get_entity_transform(scene,l.actors[j].entity,&actual));
                CHECK(fabsf(actual.position.x-l.actors[j].initial.position.x-s.shifts[row])<.00003f);
            }
        }
    }
    for(unsigned side=0;side<2U;++side)for(unsigned outside=0;outside<2U;++outside)
    {
        OK(sandbox3d_foos_rules_reset(&r));OK(sandbox3d_foos_rules_serve(&r));
        henka_transform position=l.ball.initial;position.position.x+=outside?.25f:.08f;
        const float sign=side?1.f:-1.f;if(outside)position.position.z+=sign*.76f;
        OK(henka_physics_body_set_transform(r.world,r.ball,position,true));
        OK(henka_physics_body_set_linear_velocity(r.world,r.ball,(henka_vec3){0,0,sign*2.f}));
        bool bounced=false;
        for(unsigned tick=0;tick<100U;++tick)
        {
            OK(sandbox3d_foos_rules_tick(&r,0,(henka_vec2){0}));
            sandbox3d_foos_state s;OK(sandbox3d_foos_rules_get_state(&r,&s));
            if(outside&&sign*s.ball_velocity.z<0.f){bounced=true;break;}
            if(s.awaiting_serve)break;
        }
        sandbox3d_foos_state s;OK(sandbox3d_foos_rules_get_state(&r,&s));
        CHECK(outside?(bounced&&!s.scores[0]&&!s.scores[1]):(s.awaiting_serve&&s.scores[side]==1U&&!s.scores[1U-side]));
        if(!outside)
        {
            const uint32_t score=s.scores[side];OK(sandbox3d_foos_rules_tick(&r,0,(henka_vec2){1.f,1.f}));
            OK(sandbox3d_foos_rules_get_state(&r,&s));CHECK(s.scores[side]==score);
            OK(sandbox3d_foos_rules_serve(&r));OK(sandbox3d_foos_rules_get_state(&r,&s));CHECK(s.scores[side]==score&&!s.awaiting_serve);
        }
    }
    /* A sphere only partially inside the top of the mouth is not a goal.
       Drive a real high ball across the goal plane while touching the trigger. */
    for(unsigned side=0;side<2U;++side)
    {
        OK(sandbox3d_foos_rules_reset(&r));OK(sandbox3d_foos_rules_serve(&r));
        const float sign=side?1.f:-1.f;
        henka_transform position=l.ball.initial;position.position.x+=.08f;
        position.position.z+=sign*(l.half.y+l.radius-.001f);
        position.position.y=l.boxes[7U+side].center.y+l.boxes[7U+side].extents.y+.003f;
        OK(henka_physics_body_set_transform(r.world,r.ball,position,true));
        OK(henka_physics_body_set_linear_velocity(r.world,r.ball,(henka_vec3){0,0,sign*.12f}));
        OK(sandbox3d_foos_rules_tick(&r,0,(henka_vec2){0}));
        sandbox3d_foos_state s;OK(sandbox3d_foos_rules_get_state(&r,&s));
        printf("high ball side %u p.y %.6f goal top %.6f score %u trigger overlap\n",side,
            (double)s.ball.position.y,(double)(l.boxes[7U+side].center.y+l.boxes[7U+side].extents.y),s.scores[side]);
        CHECK(!s.scores[side]&&!s.scores[1U-side]);
        /* Even after descending into the trigger behind the line, the
           above-mouth crossing must stay rejected. */
        for(unsigned tick=0;tick<10U&&!s.awaiting_serve;++tick)
        {
            OK(sandbox3d_foos_rules_tick(&r,0,(henka_vec2){0}));
            OK(sandbox3d_foos_rules_get_state(&r,&s));
            CHECK(!s.scores[side]&&!s.scores[1U-side]);
        }
    }
    sandbox3d_foos_rules_destroy(&r);henka_scene_destroy(scene);return 0;
}
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    CHECK(trial((henka_vec3){0})==0);
    CHECK(trial((henka_vec3){2.67f,-2.018f,-10.1f})==0);
    CHECK(henka_memory_get_allocation_count()==baseline);
    puts("Native foosball linked controls, both goals, rail rejection, score/serve/reset passed.");return 0;
}
