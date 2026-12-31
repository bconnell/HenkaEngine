#include <henka/physics2d.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static bool near(float a,float b) {return fabsf(a-b)<0.001f;}

static int test_linear_controller_paths(void)
{
    const henka_physics2d_box wall={{2,0},{0.25f,5},1,1,false,false};
    henka_physics2d_motion motion;
    OK(henka_physics2d_move_box_linear(&wall,1,(henka_vec2){0,0},(henka_vec2){0.25f,0.25f},
        (henka_vec2){4,2},1,false,&motion));
    CHECK(motion.blocked_x && near(motion.position.x,1.5f) && near(motion.position.y,0.75f));
    OK(henka_physics2d_move_box(&wall,1,(henka_vec2){0,0},(henka_vec2){0.25f,0.25f},
        (henka_vec2){4,2},1,false,&motion));
    CHECK(near(motion.position.y,2));
    const henka_physics2d_box floor={{0,-1},{5,1},2,1,false,false};
    const henka_controller2d_config platform={HENKA_CONTROLLER2D_PLATFORMER,{0.25f,0.25f},4,100,20,5,20,1,2,2};
    henka_controller2d_state state={0};state.grounded=true;
    henka_vec2 position={0,0.25f};
    for (size_t i=0;i<10;++i)
        OK(henka_controller2d_step_linear(&platform,&floor,1,(henka_controller2d_input){{1,0},false,false},
            1.0f/60.0f,&position,&state,&motion));
    CHECK(position.x>0.4f && near(position.y,0.25f) && state.grounded);
    henka_physics2d_linear_motion m[3]={
        {20,1,1,{-2,0},{0.5f,0.5f},{2,0},false,false},
        {10,1,1,{2,0},{0.5f,0.5f},{-2,0},false,false},
        {30,1,1,{0,4},{0.5f,0.5f},{3,4},false,false}};
    henka_physics2d_linear_motion reverse[3]={m[2],m[1],m[0]},saved[3];
    OK(henka_physics2d_resolve_linear_motions(m,3));
    OK(henka_physics2d_resolve_linear_motions(reverse,3));
    CHECK(near(m[0].target.x,-0.5f) && near(m[1].target.x,0.5f) && m[0].blocked_x && m[1].blocked_x);
    CHECK(m[2].target.x==3 && !m[2].blocked_x && m[0].target.x==reverse[2].target.x &&
        m[1].target.x==reverse[1].target.x);
    m[0].start=(henka_vec2){-2,0};m[0].target=(henka_vec2){2,0};
    m[1].start=(henka_vec2){0,-2};m[1].target=(henka_vec2){0,2};
    OK(henka_physics2d_resolve_linear_motions(m,2));
    CHECK(near(m[0].target.x,-1) && near(m[1].target.y,-1));
    m[0].start=(henka_vec2){0,0};m[1].start=(henka_vec2){0,0};
    memcpy(saved,m,sizeof(m));
    CHECK(henka_physics2d_resolve_linear_motions(m,2)==HENKA_ERROR_INVALID_STATE &&
        memcmp(saved,m,sizeof(m))==0);
    m[0].mask=0;
    OK(henka_physics2d_resolve_linear_motions(m,2));
    return 0;
}
/* The configured grace windows cover subsequent ticks, not the tick on
 * which the input was pressed or the controller left a support. */
static int test_controller_grace_windows(void)
{
    const henka_physics2d_box floor={{0,-1},{0.5f,1},1,1,false,false};
    henka_controller2d_config c={HENKA_CONTROLLER2D_PLATFORMER,{0.25f,0.25f},4,100,20,5,20,1,1,1};
    henka_result (*steps[2])(const henka_controller2d_config*,const henka_physics2d_box*,size_t,
        henka_controller2d_input,float,henka_vec2*,henka_controller2d_state*,henka_physics2d_motion*)={
        henka_controller2d_step,henka_controller2d_step_linear};
    for (size_t variant=0U;variant<2U;++variant)
    {
        henka_physics2d_motion m={0};
        henka_controller2d_state state={0};
        henka_vec2 position={0,0.3f};
        state.velocity.y=-1;
        /* Press immediately before landing. A one-tick buffer must allow
         * the jump on the first subsequent simulation tick. */
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},true,false},0.1f,&position,&state,&m));
        CHECK(state.grounded && near(position.y,0.25f));
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},false,false},0.1f,&position,&state,&m));
        CHECK(!state.grounded && state.velocity.y>0 && position.y>0.25f);
        /* A one-tick coyote window must survive the walk-off tick. */
        position=(henka_vec2){0.7f,0.25f};state=(henka_controller2d_state){0};state.grounded=true;
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{1,0},false,false},0.1f,&position,&state,&m));
        CHECK(!state.grounded && position.x>0.75f);
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},true,false},0.1f,&position,&state,&m));
        CHECK(!state.grounded && state.velocity.y>0 && position.y>0.25f);

        /* Grace expires, rather than retaining an old press indefinitely. */
        position=(henka_vec2){0,2};state=(henka_controller2d_state){0};
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},true,false},0.1f,&position,&state,&m));
        CHECK(!state.grounded && state.buffer_left==1U);
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},false,false},0.1f,&position,&state,&m));
        CHECK(!state.grounded && state.buffer_left==0U);
        for (size_t i=0U;i<10U;++i)
            OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},false,false},0.1f,&position,&state,&m));
        CHECK(state.grounded && near(position.y,0.25f) && state.velocity.y==0);
        position=(henka_vec2){0.7f,0.25f};state=(henka_controller2d_state){0};state.grounded=true;
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{1,0},false,false},0.1f,&position,&state,&m));
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},false,false},0.1f,&position,&state,&m));
        CHECK(!state.grounded && state.coyote_left==0U);
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},true,false},0.1f,&position,&state,&m));
        CHECK(state.velocity.y<0);

        /* Zero windows preserve the immediate-input behavior, without a
         * deferred jump or an opportunity after walking off a ledge. */
        c.buffer_ticks=0U;c.coyote_ticks=0U;
        position=(henka_vec2){0,0.3f};state=(henka_controller2d_state){0};state.velocity.y=-1;
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},true,false},0.1f,&position,&state,&m));
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},false,false},0.1f,&position,&state,&m));
        CHECK(state.grounded && state.velocity.y==0);
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},true,false},0.1f,&position,&state,&m));
        CHECK(!state.grounded && state.velocity.y>0);
        position=(henka_vec2){0.7f,0.25f};state=(henka_controller2d_state){0};state.grounded=true;
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{1,0},false,false},0.1f,&position,&state,&m));
        OK(steps[variant](&c,&floor,1,(henka_controller2d_input){{0,0},true,false},0.1f,&position,&state,&m));
        CHECK(!state.grounded && state.velocity.y<0);
        c.buffer_ticks=1U;c.coyote_ticks=1U;
    }
    return 0;
}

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

static bool broadphase_reference(const henka_physics2d_body* a,const henka_physics2d_body* b,float seconds)
{
    double ax=a->position.x,ay=a->position.y,bx=b->position.x,by=b->position.y;
    double ex=ax+(double)a->velocity.x*seconds,ey=ay+(double)a->velocity.y*seconds;
    double fx=bx+(double)b->velocity.x*seconds,fy=by+(double)b->velocity.y*seconds;
    return (a->inverse_mass>0 || b->inverse_mass>0) &&
        (a->layer&b->mask)!=0U && (b->layer&a->mask)!=0U &&
        fmin(ax,ex)-a->half.x<=fmax(bx,fx)+b->half.x &&
        fmin(bx,fx)-b->half.x<=fmax(ax,ex)+a->half.x &&
        fmin(ay,ey)-a->half.y<=fmax(by,fy)+b->half.y &&
        fmin(by,fy)-b->half.y<=fmax(ay,ey)+a->half.y;
}

static int test_broadphase(void)
{
    henka_physics2d_body bodies[HENKA_PHYSICS2D_MAX_BODIES];
    static henka_physics2d_pair pairs[HENKA_PHYSICS2D_MAX_PAIRS];
    size_t required,n;
    /* Scrambled spatial ordering and pair indices spanning both bit words. */
    for (size_t i=0U;i<HENKA_PHYSICS2D_MAX_BODIES;++i)
    {
        float x=(float)((i*37U)%19U)-9.0f,y=(float)((i*11U)%13U)-6.0f;
        bodies[i]=(henka_physics2d_body){{x,y},{0.75f,0.75f},{0,0},
            (uint64_t)i+1U,1U,1U,1,0,0,0};
        if (i%7U==0U) bodies[i].inverse_mass=0;
        else bodies[i].velocity=(henka_vec2){(float)((i*3U)%11U)-5,(float)((i*5U)%9U)-4};
        if (i%5U==0U) bodies[i].mask=0U;
    }
    for (size_t pass=0U;pass<2U;++pass)
    {
        float seconds=pass ? 0.1f : 0.0f;
        OK(henka_physics2d_broadphase(bodies,HENKA_PHYSICS2D_MAX_BODIES,seconds,NULL,0,&required));
        CHECK(required>0U && required<HENKA_PHYSICS2D_MAX_PAIRS);
        pairs[0]=(henka_physics2d_pair){99,100};
        CHECK(henka_physics2d_broadphase(bodies,HENKA_PHYSICS2D_MAX_BODIES,seconds,pairs,required-1U,&n)==HENKA_ERROR_LIMIT);
        CHECK(n==required && pairs[0].first_id==99 && pairs[0].second_id==100);
        OK(henka_physics2d_broadphase(bodies,HENKA_PHYSICS2D_MAX_BODIES,seconds,pairs,HENKA_PHYSICS2D_MAX_PAIRS,&n));
        CHECK(n==required);
        n=0U;
        for (size_t i=0U;i<HENKA_PHYSICS2D_MAX_BODIES;++i)
            for (size_t j=i+1U;j<HENKA_PHYSICS2D_MAX_BODIES;++j)
                if (broadphase_reference(&bodies[i],&bodies[j],seconds))
                {
                    CHECK(n<required && pairs[n].first_id==bodies[i].id && pairs[n].second_id==bodies[j].id);
                    ++n;
                }
        CHECK(n==required);
    }
    for (size_t i=0U;i<HENKA_PHYSICS2D_MAX_BODIES;++i)
    {
        bodies[i].position=(henka_vec2){0,0}; bodies[i].velocity=(henka_vec2){0,0};
        bodies[i].inverse_mass=1; bodies[i].mask=1;
    }
    OK(henka_physics2d_broadphase(bodies,HENKA_PHYSICS2D_MAX_BODIES,0,pairs,HENKA_PHYSICS2D_MAX_PAIRS,&n));
    CHECK(n==HENKA_PHYSICS2D_MAX_PAIRS && pairs[n-1U].second_id==HENKA_PHYSICS2D_MAX_BODIES);
    for (size_t i=0U;i<HENKA_PHYSICS2D_MAX_BODIES;++i) bodies[i].position.x=(float)i*10;
    OK(henka_physics2d_broadphase(bodies,HENKA_PHYSICS2D_MAX_BODIES,0,pairs,HENKA_PHYSICS2D_MAX_PAIRS,&n));
    CHECK(n==0U);
    bodies[0].velocity.x=100;
    OK(henka_physics2d_broadphase(bodies,HENKA_PHYSICS2D_MAX_BODIES,0.1f,pairs,HENKA_PHYSICS2D_MAX_PAIRS,&n));
    CHECK(n==1U && pairs[0].first_id==1U && pairs[0].second_id==2U);
    bodies[1].id=1U;
    CHECK(henka_physics2d_broadphase(bodies,HENKA_PHYSICS2D_MAX_BODIES,0,pairs,HENKA_PHYSICS2D_MAX_PAIRS,&n)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(n==1U && pairs[0].first_id==1U && pairs[0].second_id==2U);
    return 0;
}

static int test_swept_triggers(void)
{
    /* Diagonal movement hits the wall, then slides upward. A trigger
     * behind the wall is not reached. The actual bend, rather than its
     * straight chord, crosses the narrow first trigger. */
    const henka_physics2d_box boxes[]={
        {{0,0},{0.1f,10},1,1,false,false},
        {{-0.35f,0.5f},{0.01f,0.01f},2,1,true,false},
        {{1,1},{0.2f,0.2f},3,1,true,false},
        {{-0.35f,1.2f},{0.02f,0.02f},4,2,true,false},
        {{-0.35f,2.0f},{0.02f,0.02f},5,1,true,false}};
    henka_physics2d_motion motion;
    CHECK(henka_physics2d_move_box(boxes,5,(henka_vec2){-2,-1},(henka_vec2){0.25f,0.25f},
        (henka_vec2){4,4},1,false,&motion)==HENKA_SUCCESS);
    CHECK(motion.path_count==3U && motion.blocked_x && motion.position.y>2.99f);
    uint64_t ids[5]={0};size_t count=0;
    CHECK(henka_physics2d_sweep_triggers(boxes,5,&motion,(henka_vec2){0.25f,0.25f},1,
        NULL,0,&count)==HENKA_SUCCESS && count==2U);
    ids[0]=99;
    CHECK(henka_physics2d_sweep_triggers(boxes,5,&motion,(henka_vec2){0.25f,0.25f},1,
        ids,1,&count)==HENKA_ERROR_LIMIT && ids[0]==99 && count==2U);
    CHECK(henka_physics2d_sweep_triggers(boxes,5,&motion,(henka_vec2){0.25f,0.25f},1,
        ids,5,&count)==HENKA_SUCCESS && count==2U && ids[0]==2 && ids[1]==5);
    /* Repeated segment visits remain a single observation. */
    henka_physics2d_motion back={0};
    back.path_count=3;back.path[0]=(henka_vec2){-2,2};
    back.path[1]=(henka_vec2){-0.35f,2};back.path[2]=back.path[0];back.position=back.path[2];
    CHECK(henka_physics2d_sweep_triggers(boxes,5,&back,(henka_vec2){0.25f,0.25f},1,
        ids,5,&count)==HENKA_SUCCESS && count==1U && ids[0]==5);
    back.path_count=5;
    CHECK(henka_physics2d_sweep_triggers(boxes,5,&back,(henka_vec2){0.25f,0.25f},1,
        ids,5,&count)==HENKA_ERROR_INVALID_ARGUMENT && ids[0]==5);
    return 0;
}
int main(void)
{
    if (test_swept_triggers()!=0) return 1;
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
    CHECK(test_linear_controller_paths()==0);
    CHECK(test_controller_grace_windows()==0);
    CHECK(test_dynamic_bodies()==0);
    CHECK(test_broadphase()==0);
    puts("2D continuous collision, overlap queries, controllers and dynamic body fixtures passed"); return 0;
}
