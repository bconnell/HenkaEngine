#include <henka/memory.h>
#include <henka/physics.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"sphere contact:%d: %s\n",__LINE__,#x); ++failures; } } while (0)
#define OK(x) do { if ((x)!=HENKA_SUCCESS) { fprintf(stderr,"sphere setup:%d: %s\n",__LINE__,#x); exit(2); } } while (0)

static const float radius=.028575f,mass=.17f;

static henka_physics_body_id add(henka_physics_world* w,henka_physics_body_type type,
    henka_physics_collider_desc shape,henka_vec3 position,henka_physics_material material)
{
    henka_physics_body_desc d={0};
    d.type=type;d.transform=henka_transform_identity();d.transform.position=position;
    d.mass=mass;d.collider=shape;d.material=material;
    henka_physics_body_id id=0;
    OK(henka_physics_body_create(w,&d,&id));return id;
}

/* A solid sphere sliding on stationary cloth reaches 5/7 of its initial
 * speed when slip stops (conservation of angular momentum about contact).
 * A sphere already in pure roll has no sliding friction to dissipate. */
static void cloth(float dt,bool rolling,bool reverse,bool ccd,bool global,unsigned surface)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0,-9.81f,0}));
    OK(henka_physics_world_set_fixed_timestep(w,dt));
    OK(henka_physics_world_set_continuous_collision(w,ccd));
    const henka_physics_material mat={.static_friction=.22f,.dynamic_friction=.18f};
    if (global) (void)add(w,HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_oriented_box((henka_vec3){.1f,.1f,.1f}),(henka_vec3){-9,0,0},mat);
    const henka_vec3 vertices[]={{-1.185f,0,-.635f},{1.185f,0,-.635f},
        {1.185f,0,.635f},{-1.185f,0,.635f}};
    const uint32_t indices[]={0,2,1,0,3,2};
    const henka_physics_collider_desc floor=surface==2?
        henka_physics_collider_triangle_mesh(vertices,4,indices,6):surface==1?
        henka_physics_collider_plane((henka_vec3){0,1,0},0):
        henka_physics_collider_box((henka_vec3){1.185f,.05f,.635f});
    const henka_vec3 floor_position={0,surface?0:-.05f,0};
    if (!reverse) (void)add(w,HENKA_PHYSICS_BODY_STATIC,floor,floor_position,mat);
    const henka_vec3 center={-.8f,radius+.0001f,0};
    const henka_physics_body_id ball=add(w,HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(radius),center,mat);
    if (reverse) (void)add(w,HENKA_PHYSICS_BODY_STATIC,floor,floor_position,mat);
    const henka_vec3 point={center.x,center.y+(rolling?.4f*radius:0),center.z};
    OK(henka_physics_body_apply_impulse_at_point(w,ball,(henka_vec3){mass,0,0},point));
    for (unsigned i=0;i<(unsigned)(.5f/dt);++i) OK(henka_physics_world_step_fixed(w));
    henka_physics_body_state s;
    OK(henka_physics_body_get_state(w,ball,&s));
    const double v=s.linear_velocity.x,omega=s.angular_velocity.z;
    const double slip=v+omega*radius;
    const double target=rolling?1.0:5.0/7.0;
    printf("cloth %g Hz roll=%d reversed=%d CCD=%d global=%d surface=%u v=%.6f omega=%.6f slip=%.6f target=%.6f\n",
        (double)(1.f/dt),rolling,reverse,ccd,global,surface,v,omega,slip,target);
    CHECK(fabs(v-target)<.015);
    CHECK(fabs(slip)<.004);
    CHECK(fabs(s.transform.position.y-radius)<.005);
    CHECK(fabs(s.linear_velocity.z)<.001);
    henka_physics_world_destroy(w);
}

static void collision(float dt)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0}));
    OK(henka_physics_world_set_fixed_timestep(w,dt));
    const henka_physics_material mat={.restitution=1};
    const henka_physics_body_id a=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),
        (henka_vec3){-.55f,radius,0},mat);
    const henka_physics_body_id b=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),
        (henka_vec3){-.15f,radius,0},mat);
    OK(henka_physics_body_apply_impulse_at_point(w,a,(henka_vec3){mass,0,0},(henka_vec3){-.55f,radius,0}));
    for (unsigned i=0;i<(unsigned)(.8f/dt);++i) OK(henka_physics_world_step_fixed(w));
    henka_physics_body_state x,y;
    OK(henka_physics_body_get_state(w,a,&x));OK(henka_physics_body_get_state(w,b,&y));
    CHECK(fabsf(x.linear_velocity.x)<.001f);
    CHECK(fabsf(y.linear_velocity.x-1)<.001f);
    CHECK(fabsf(mass*(x.linear_velocity.x+y.linear_velocity.x)-mass)<.001f);
    CHECK(fabsf(.5f*mass*(x.linear_velocity.x*x.linear_velocity.x+
        y.linear_velocity.x*y.linear_velocity.x)-.5f*mass)<.0001f);
    CHECK(fabsf(x.angular_velocity.z)+fabsf(y.angular_velocity.z)<.001f);
    henka_physics_world_destroy(w);
}

static void oblique(float dt,bool global)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0}));
    OK(henka_physics_world_set_fixed_timestep(w,dt));
    OK(henka_physics_world_set_continuous_collision(w,true));
    const henka_physics_material mat={.restitution=1,.static_friction=.3f,.dynamic_friction=.2f};
    if (global) (void)add(w,HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_oriented_box((henka_vec3){.1f,.1f,.1f}),(henka_vec3){-9,0,0},mat);
    const henka_physics_body_id a=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),
        (henka_vec3){-radius,0,0},mat);
    const henka_physics_body_id b=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),
        (henka_vec3){radius,0,0},mat);
    OK(henka_physics_body_apply_impulse_at_point(w,a,(henka_vec3){mass,.2f*mass,0},(henka_vec3){-radius,0,0}));
    OK(henka_physics_world_step_fixed(w));
    henka_physics_body_state x,y;
    OK(henka_physics_body_get_state(w,a,&x));OK(henka_physics_body_get_state(w,b,&y));
    const double inertia=.4*mass*radius*radius;
    const double energy=.5*mass*(henka_vec3_dot(x.linear_velocity,x.linear_velocity)+
        henka_vec3_dot(y.linear_velocity,y.linear_velocity))+.5*inertia*
        (henka_vec3_dot(x.angular_velocity,x.angular_velocity)+henka_vec3_dot(y.angular_velocity,y.angular_velocity));
    const double l=mass*(henka_vec3_cross(x.transform.position,x.linear_velocity).z+
        henka_vec3_cross(y.transform.position,y.linear_velocity).z)+inertia*(x.angular_velocity.z+y.angular_velocity.z);
    printf("oblique %g Hz global=%d Va=(%.6f,%.6f) Vb=(%.6f,%.6f) spin=(%.6f,%.6f) energy %.9f L %.9f\n",
        (double)(1.f/dt),global,(double)x.linear_velocity.x,(double)x.linear_velocity.y,
        (double)y.linear_velocity.x,(double)y.linear_velocity.y,(double)x.angular_velocity.z,
        (double)y.angular_velocity.z,energy,l);
    CHECK(fabs(x.linear_velocity.x+y.linear_velocity.x-1)<.001);
    CHECK(fabs(x.linear_velocity.y+y.linear_velocity.y-.2)<.001);
    CHECK(x.angular_velocity.z<-.1f&&y.angular_velocity.z<-.1f);
    CHECK(energy<=.5*mass*1.04+.000001);
    CHECK(fabs(l+mass*radius*.2)<.000005);
    henka_physics_world_destroy(w);
}

/* A sphere outside the BC edge must not collide with an infinite
 * triangle-plane extension; a nearby sphere must witness the finite edge. */
static void finite_triangle_edge(bool ccd,bool reverse,bool near)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0}));
    OK(henka_physics_world_set_continuous_collision(w,ccd));
    const henka_vec3 v[]={{0,0,0},{1,0,0},{0,0,1}};
    const uint32_t indices[]={0,reverse?2U:1U,reverse?1U:2U};
    const henka_physics_material mat={0};
    (void)add(w,HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_triangle_mesh(v,3,indices,3),(henka_vec3){0},mat);
    const float x=near?.53f:.8f;
    const henka_physics_body_id id=add(w,HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(.1f),(henka_vec3){x,.03f,x},mat);
    OK(henka_physics_world_step_fixed(w));
    size_t n=0;
    const henka_physics_contact* contacts=henka_physics_world_get_contacts(w,&n);
    printf("Finite BC edge CCD=%d reversed=%d near=%d contacts=%zu\n",ccd,reverse,near,n);
    if (near)
    {
        CHECK(n==1U);
        if (n==1U)
        {
            CHECK(fabsf(contacts[0].point.x-.5f)<.0001f);
            CHECK(fabsf(contacts[0].point.z-.5f)<.0001f);
            CHECK(fabsf(contacts[0].point.y)<.0001f);
        }
    }
    else
    {
        henka_physics_body_state b;
        OK(henka_physics_body_get_state(w,id,&b));
        CHECK(n==0);
        CHECK(fabsf(b.transform.position.x-x)<.00001f&&fabsf(b.transform.position.y-.03f)<.00001f&&fabsf(b.transform.position.z-x)<.00001f);
    }
    henka_physics_world_destroy(w);
}

/* At a float-published resting height, a crossing of an indexed
 * coplanar interior edge is not a blocking wall. No CCD budget spin. */
static void crossed_mesh_edge(float dt,bool reverse)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0,-9.81f,0}));
    OK(henka_physics_world_set_fixed_timestep(w,dt));
    OK(henka_physics_world_set_continuous_collision(w,true));
    const float y=-2.128f;
    const henka_vec3 vertices[]={{-2.585f,y,-3.545f},{-.215f,y,-3.545f},
        {-.215f,y,-2.275f},{-2.585f,y,-2.275f}};
    const uint32_t indices[]={0,reverse?1U:2U,reverse?2U:1U,0,reverse?2U:3U,reverse?3U:2U};
    const henka_physics_material mat={.static_friction=.22f,.dynamic_friction=.18f};
    (void)add(w,HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_triangle_mesh(vertices,4,indices,6),(henka_vec3){0},mat);
    const henka_vec3 center={-.88f,y+radius+.0001f,-2.91f};
    const henka_physics_body_id ball=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),center,mat);
    OK(henka_physics_body_apply_impulse_at_point(w,ball,(henka_vec3){0,0,mass},
        (henka_vec3){center.x,center.y+.4f*radius,center.z}));
    henka_result status=HENKA_SUCCESS;
    for (unsigned i=0;i<(unsigned)(.5f/dt);++i)
    {
        status=henka_physics_world_step_fixed(w);
        if (status!=HENKA_SUCCESS) break;
    }
    henka_physics_body_state s;
    OK(henka_physics_body_get_state(w,ball,&s));
    printf("Indexed coplanar seam %.0f Hz reversed=%d result=%d vz=%.9f z=%.9f\n",
        (double)(1.f/dt),reverse,status,(double)s.linear_velocity.z,(double)s.transform.position.z);
    CHECK(status==HENKA_SUCCESS);
    CHECK(fabs(s.linear_velocity.z-1)<.0002f);
    CHECK(s.transform.position.z>center.z+.47f);
    henka_physics_world_destroy(w);
}

/* Distant geometry must not consume detailed triangle traversal budget
 * merely because it is in the same world. The actual near wall still blocks. */
static void distant_mesh_budget(void)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0}));
    OK(henka_physics_world_set_fixed_timestep(w,.1f));
    OK(henka_physics_world_set_continuous_collision(w,true));
    enum { SIDE=48, VERTICES=(SIDE+1)*(SIDE+1), INDICES=6*SIDE*SIDE };
    henka_vec3* vertices=calloc(VERTICES,sizeof*vertices);
    uint32_t* indices=calloc(INDICES,sizeof*indices);
    if (!vertices||!indices) exit(2);
    for (unsigned z=0;z<=SIDE;++z) for (unsigned x=0;x<=SIDE;++x)
        vertices[z*(SIDE+1)+x]=(henka_vec3){(float)x,0,(float)z};
    unsigned n=0;
    for (unsigned z=0;z<SIDE;++z) for (unsigned x=0;x<SIDE;++x)
    {
        const unsigned a=z*(SIDE+1)+x,b=a+1,c=a+SIDE+1,d=c+1;
        indices[n++]=a;indices[n++]=d;indices[n++]=b;
        indices[n++]=a;indices[n++]=c;indices[n++]=d;
    }
    const henka_physics_material mat={0};
    for (unsigned i=0;i<4;++i)
        (void)add(w,HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_triangle_mesh(vertices,VERTICES,indices,INDICES),
            (henka_vec3){100+60.f*i,0,0},mat);
    free(vertices);free(indices);
    const henka_vec3 wall[]={{0,-1,-1},{0,1,-1},{0,1,1},{0,-1,1}};
    const uint32_t wall_indices[]={0,1,2,0,2,3};
    (void)add(w,HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_triangle_mesh(wall,4,wall_indices,6),(henka_vec3){0},mat);
    henka_physics_body_id ids[20];
    for (unsigned i=0;i<20;++i)
    {
        ids[i]=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(.1f),(henka_vec3){-1,0,3.f*i},mat);
        OK(henka_physics_body_apply_impulse_at_point(w,ids[i],(henka_vec3){20*mass,0,0},(henka_vec3){-1,0,3.f*i}));
    }
    const henka_result status=henka_physics_world_step_fixed(w);
    printf("Distant mesh workload: result=%d, 368640 unrelated triangle-pair candidates before exact culling\n",status);
    CHECK(status==HENKA_SUCCESS);
    if (status==HENKA_SUCCESS)
    {
        for (unsigned i=0;i<20;++i)
        {
            henka_physics_body_state s;
            OK(henka_physics_body_get_state(w,ids[i],&s));
            CHECK(fabs(s.transform.position.x-(i?1.f:-.1f))<.0001);
        }
    }
    henka_physics_world_destroy(w);
}

/* A fast impact must still rebound, but a ball resting on a supported
 * triangle plane must not rebound from its own per-tick gravity impulse. */
static void supported_sphere_rest(float dt,bool advanced)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0,-9.81f,0}));
    OK(henka_physics_world_set_fixed_timestep(w,dt));
    OK(henka_physics_world_set_continuous_collision(w,true));
    const henka_vec3 v[]={{-2,0,-2},{2,0,-2},{2,0,2},{-2,0,2}};
    const uint32_t ix[]={0,2,1,0,3,2};
    const henka_physics_material mat={.restitution=.92f};
    (void)add(w,HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_triangle_mesh(v,4,ix,6),(henka_vec3){0},mat);
    if(advanced)(void)add(w,HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_oriented_box((henka_vec3){.5f,.5f,.5f}),
        (henka_vec3){10,0,10},mat);
    const henka_physics_body_id ball=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),
        (henka_vec3){0,radius+.0001f,0},mat);
    float max_rest=0;
    for(unsigned i=0;i<180;++i)
    {
        OK(henka_physics_world_step_fixed(w));
        henka_physics_body_state state;OK(henka_physics_body_get_state(w,ball,&state));
        if(i>=60)max_rest=fmaxf(max_rest,fabsf(state.linear_velocity.y));
    }
    printf("Supported high-rest sphere %.0f Hz advanced=%d rest m/s %.8f\n",(double)(1.f/dt),advanced,(double)max_rest);
    CHECK(max_rest<.02f);
    OK(henka_physics_body_set_linear_velocity(w,ball,(henka_vec3){0,-2,0}));
    OK(henka_physics_world_step_fixed(w));
    henka_physics_body_state state;OK(henka_physics_body_get_state(w,ball,&state));
    CHECK(state.linear_velocity.y>1.5f);
    henka_physics_world_destroy(w);
}

/* A dense rack has many legitimate time-separated impacts in one
 * fixed tick. Preserve contact order and exact support rather than
 * rejecting ordinary motion at a scene-independent total of 32. */
static void dense_sphere_rack(void)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0,-9.81f,0}));
    OK(henka_physics_world_set_fixed_timestep(w,1.f/60));
    OK(henka_physics_world_set_continuous_collision(w,true));
    const float floor=-2.128f, pitch=2.f*radius+.00015f;
    const henka_physics_material balls={.restitution=.85f,.static_friction=.22f,.dynamic_friction=.18f,
        .linear_damping=.28f,.angular_damping=.35f};
    const henka_vec3 center={-1.03f,floor+radius+.0001f,-2.91f};
    const henka_vec3 start={-2.05f,center.y,center.z};
    henka_physics_body_id ids[16];unsigned n=0;
    ids[n++]=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),start,balls);
    for(unsigned row=0;row<5;++row)
        for(unsigned col=0;col<=row;++col)
            ids[n++]=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),
                (henka_vec3){center.x+(float)row*.8660254f*pitch,start.y,center.z+((float)col-(float)row*.5f)*pitch},balls);
    const henka_vec3 v[]={{-3,floor,-5},{2,floor,-5},{2,floor,-1},{-3,floor,-1}};
    const uint32_t ix[]={0,2,1,0,3,2};
    (void)add(w,HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_triangle_mesh(v,4,ix,6),
        (henka_vec3){0},(henka_physics_material){.static_friction=.22f,.dynamic_friction=.18f});
    for(unsigned i=0;i<60;++i)OK(henka_physics_world_step_fixed(w));
    henka_physics_body_state st;OK(henka_physics_body_get_state(w,ids[0],&st));
    henka_vec3 point=st.transform.position;point.y+=.4f*radius;
    OK(henka_physics_body_apply_impulse_at_point(w,ids[0],(henka_vec3){2*mass,0,0},point));
    henka_result result=HENKA_SUCCESS;size_t maximum=0;
    for(unsigned i=0;i<180;++i)
    {
        result=henka_physics_world_step_fixed(w);
        if(result!=HENKA_SUCCESS){printf("Dense rack error at tick %u: %d\n",i,result);break;}
        const size_t batches=henka_physics_world_get_contact_solver_stats(w).impact_batches;
        if(batches>maximum)maximum=batches;
    }
    unsigned moved=0;
    for(unsigned i=1;i<16;++i){
        OK(henka_physics_body_get_state(w,ids[i],&st));
        CHECK(fabsf(st.transform.position.y-(floor+radius))<.01f);
        if(hypotf(st.linear_velocity.x,st.linear_velocity.z)>.01f)++moved;
    }
    printf("Dense rack 180 steps: status=%d maximum distinct time batches=%zu moving=%u\n",result,maximum,moved);
    CHECK(result==HENKA_SUCCESS);CHECK(maximum>32U);CHECK(moved>=5U);
    henka_physics_world_destroy(w);
}

/* An adjacent unwelded finite edge is inside the manifold skin but
 * not an inward blocker. Its slightly tilted group normal cannot replace
 * the true planar timed hit under a slowly rolling sphere. */
static void exact_spherical_timed_normal(void)
{
    henka_physics_world* w=NULL;
    OK(henka_physics_world_create(&w));
    OK(henka_physics_world_set_gravity(w,(henka_vec3){0}));
    OK(henka_physics_world_set_fixed_timestep(w,1.f/60));
    OK(henka_physics_world_set_continuous_collision(w,true));
    const henka_vec3 v[]={{-1,0,-.00004f},{1,0,-.00004f},{0,0,-1},
        {-1,0,-.00004f},{1,0,-.00004f},{0,0,1}};
    const uint32_t ix[]={0,1,2,3,5,4};const henka_physics_material mat={0};
    const henka_physics_body_id ball=add(w,HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(radius),
        (henka_vec3){0,radius,0},mat);
    (void)add(w,HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_triangle_mesh(v,6,ix,6),(henka_vec3){0},mat);
    OK(henka_physics_body_set_linear_velocity(w,ball,(henka_vec3){.01f,-.00003455f,.0316f}));
    const henka_result status=henka_physics_world_step_fixed(w);
    henka_physics_body_state state;OK(henka_physics_body_get_state(w,ball,&state));
    printf("Exact spherical timed normal result=%d y velocity %.9f z %.9f\n",status,(double)state.linear_velocity.y,(double)state.transform.position.z);
    CHECK(status==HENKA_SUCCESS);CHECK(fabsf(state.linear_velocity.y)<1e-6f);
    CHECK(state.transform.position.z>.0005f);
    henka_physics_world_destroy(w);
}

int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    exact_spherical_timed_normal();
    dense_sphere_rack();
    distant_mesh_budget();
    for (unsigned mode=0;mode<8;++mode)
        finite_triangle_edge((mode&1)!=0,(mode&2)!=0,(mode&4)!=0);
    for (unsigned i=0;i<2;++i)
    {
        const float dt=1.f/(i?240.f:60.f);
        supported_sphere_rest(dt,false);supported_sphere_rest(dt,true);
        collision(dt);
        crossed_mesh_edge(dt,false);crossed_mesh_edge(dt,true);
        oblique(dt,false);oblique(dt,true);
        for (unsigned mode=0;mode<24;++mode)
            for (unsigned r=0;r<2;++r)
                cloth(dt,r!=0,(mode&1)!=0,(mode&2)!=0,(mode&4)!=0,mode/8);
    }
    CHECK(henka_memory_get_allocation_count()==before);
    return failures?1:0;
}
