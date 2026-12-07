#include <henka/physics2d.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static bool near(float a,float b) {return fabsf(a-b)<0.001f;}

static int test_dynamic_bodies(void)
{
    const henka_physics2d_body floor_body={{0,-1},{20,1},{0,0},1,1,1,0,0,1,0};
    henka_physics2d_body bodies[3]={floor_body,
        {{0,4},{0.5f,0.5f},{0,0},2,1,1,1,0,1,1},
        {{0,6},{0.5f,0.5f},{0,0},3,1,1,1,0,1,1}};
    henka_physics2d_body next[3], saved[3], repeat[3];
    henka_physics2d_step_config c={{0,-10},1.0f/60.0f,0.5f,4,24};
    for (int i=0;i<360;++i)
        OK(henka_physics2d_step_bodies(&c,bodies,3,bodies,3));
    CHECK(near(bodies[0].position.y,-1) && near(bodies[1].position.y,0.5f) &&
        near(bodies[2].position.y,1.5f));
    CHECK(fabsf(bodies[1].velocity.y)<0.01f && fabsf(bodies[2].velocity.y)<0.01f);
    OK(henka_physics2d_step_bodies(&c,bodies,3,next,3));
    OK(henka_physics2d_step_bodies(&c,bodies,3,repeat,3));
    for (size_t i=0U;i<3U;++i)
        CHECK(next[i].position.x==repeat[i].position.x && next[i].position.y==repeat[i].position.y &&
            next[i].velocity.x==repeat[i].velocity.x && next[i].velocity.y==repeat[i].velocity.y);
    c.gravity=(henka_vec2){0,0}; c.dt=0.1f; c.substeps=4;
    bodies[0]=(henka_physics2d_body){{-0.6f,0},{0.5f,0.5f},{2,0},1,1,1,1,1,0,0};
    bodies[1]=(henka_physics2d_body){{0.6f,0},{0.5f,0.5f},{-2,0},2,1,1,1,1,0,0};
    OK(henka_physics2d_step_bodies(&c,bodies,2,next,3));
    CHECK(near(next[0].velocity.x,-2) && near(next[1].velocity.x,2));
    CHECK(near(next[0].velocity.x+next[1].velocity.x,0));
    /* Unequal masses preserve linear momentum for a frictionless collision. */
    bodies[1].inverse_mass=0.5f;
    OK(henka_physics2d_step_bodies(&c,bodies,2,next,3));
    CHECK(near(next[0].velocity.x+2*next[1].velocity.x,-2));
    /* Symmetric filtering disables a pair even if one side accepts it. */
    bodies[1].mask=0U;
    OK(henka_physics2d_step_bodies(&c,bodies,2,next,3));
    CHECK(near(next[0].position.x,-0.4f) && near(next[1].position.x,0.4f));
    /* Contact friction decreases tangential speed on a static floor. */
    c.gravity=(henka_vec2){0,-10}; c.dt=1.0f/60.0f;
    bodies[0]=floor_body;
    bodies[1]=(henka_physics2d_body){{0,0.5f},{0.5f,0.5f},{3,0},2,1,1,1,0,1,1};
    OK(henka_physics2d_step_bodies(&c,bodies,2,next,3));
    CHECK(next[1].velocity.x<3 && next[1].velocity.x>0 && near(next[1].position.y,0.5f));
    memset(next,0xa5,sizeof(next)); memcpy(saved,next,sizeof(next));
    bodies[1].velocity.x=10000;
    CHECK(henka_physics2d_step_bodies(&c,bodies,2,next,3)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(next,saved,sizeof(next))==0);
    bodies[1].velocity.x=0; bodies[1].id=1;
    CHECK(henka_physics2d_step_bodies(&c,bodies,2,next,3)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(next,saved,sizeof(next))==0);
    bodies[1].id=2;
    CHECK(henka_physics2d_step_bodies(&c,bodies,2,next,1)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(next,saved,sizeof(next))==0);
    /* Impossible squeeze: fail rather than commit an unresolved overlap. */
    bodies[0]=(henka_physics2d_body){{-0.5f,0},{0.5f,5},{0,0},1,1,1,0,0,0,0};
    bodies[1]=(henka_physics2d_body){{0.25f,0},{0.5f,0.5f},{0,0},2,1,1,1,0,0,0};
    bodies[2]=(henka_physics2d_body){{1.0f,0},{0.5f,5},{0,0},3,1,1,0,0,0,0};
    CHECK(henka_physics2d_step_bodies(&c,bodies,3,next,3)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(next,saved,sizeof(next))==0);
    return 0;
}
int main(void)
{
    henka_physics2d_box b[]={{{0,-1},{10,1},1,1,false,false},{{3,3},{0.5f,5},2,1,false,false},{{0,3},{2,0.2f},3,1,false,true},{{0,0.5f},{1,1},4,2,true,false}};
    henka_physics2d_motion m={0},saved;
    henka_vec2 h={0.5f,0.5f},p={0,2}; size_t n; uint64_t ids[4]={0};
    OK(henka_physics2d_move_box(b,4,p,h,(henka_vec2){0,-100},1,false,&m)); CHECK(m.grounded && m.ground_id==1 && near(m.position.y,0.5f));
    OK(henka_physics2d_move_box(b,4,(henka_vec2){0,0.5f},h,(henka_vec2){100,0},1,false,&m)); CHECK(m.blocked_x && m.grounded && near(m.position.x,2));
    OK(henka_physics2d_move_box(b,4,(henka_vec2){2,0.5f},h,(henka_vec2){-1,1},1,false,&m)); CHECK(!m.blocked_x && !m.blocked_y && near(m.position.x,1));
    OK(henka_physics2d_move_box(b,4,(henka_vec2){0,6},h,(henka_vec2){0,-10},1,false,&m)); CHECK(m.grounded && m.ground_id==3 && near(m.position.y,3.7f));
    OK(henka_physics2d_move_box(b,4,(henka_vec2){0,6},h,(henka_vec2){0,-10},1,true,&m)); CHECK(m.ground_id==1);
    OK(henka_physics2d_move_box(b,4,(henka_vec2){0,1},h,(henka_vec2){0,5},1,false,&m)); CHECK(!m.blocked_y && near(m.position.y,6));
    saved=m; CHECK(henka_physics2d_move_box(b,4,(henka_vec2){0,-1},h,(henka_vec2){0,1},1,false,&m)==HENKA_ERROR_INVALID_STATE); CHECK(memcmp(&saved,&m,sizeof(m))==0);
    OK(henka_physics2d_overlap_circle(b,4,(henka_vec2){0,0.5f},0.6f,3,ids,4,&n)); CHECK(n==2 && ids[0]==1 && ids[1]==4);
    ids[0]=99; CHECK(henka_physics2d_overlap_box(b,4,(henka_vec2){0,0.5f},h,3,ids,1,&n)==HENKA_ERROR_LIMIT); CHECK(n==2 && ids[0]==99);
    henka_controller2d_config c={HENKA_CONTROLLER2D_PLATFORMER,{0.5f,0.5f},5,50,20,7,30,1,4,4};
    henka_controller2d_state s={0}; p=(henka_vec2){0,5};
    for (int i=0;i<180;++i) OK(henka_controller2d_step(&c,b,2,(henka_controller2d_input){{0,0},false,false},1.0f/60,&p,&s,&m));
    CHECK(s.grounded && near(p.y,0.5f));
    OK(henka_controller2d_step(&c,b,2,(henka_controller2d_input){{0,0},true,false},1.0f/60,&p,&s,&m)); CHECK(!s.grounded && s.velocity.y>0 && p.y>0.5f);
    for (int i=0;i<180;++i) OK(henka_controller2d_step(&c,b,2,(henka_controller2d_input){{1,0},false,false},1.0f/60,&p,&s,&m));
    CHECK(s.grounded && near(p.x,2) && s.velocity.x==0);
    c.mode=HENKA_CONTROLLER2D_TOP_DOWN; s=(henka_controller2d_state){0}; p=(henka_vec2){0,0};
    for (int i=0;i<60;++i) OK(henka_controller2d_step(&c,NULL,0,(henka_controller2d_input){{1,1},false,false},1.0f/60,&p,&s,&m));
    CHECK(near(hypotf(s.velocity.x,s.velocity.y),5) && near(p.x,p.y));
    henka_vec2 old=p; henka_controller2d_state old_s=s;
    CHECK(henka_controller2d_step(&c,NULL,0,(henka_controller2d_input){{1,1},false,false},NAN,&p,&s,&m)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&p,&old,sizeof(p))==0 && memcmp(&s,&old_s,sizeof(s))==0);
    CHECK(test_dynamic_bodies()==0);
    puts("2D continuous collision, overlap queries, controllers and dynamic body fixtures passed"); return 0;
}
