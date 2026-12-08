#include <henka/physics2d_tools.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"physics tools line %d: %s\n",__LINE__,#x); return 1; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_world2d world,scratch,saved;
static henka_world2d_body body(uint64_t id,float x,float y)
{
    henka_world2d_body b={0};
    b.id=id; b.position=(henka_vec2){x,y}; b.shape.radius=0.5f;
    b.inverse_mass=b.inverse_inertia=1.0f; b.layer=b.mask=1U; b.gravity_scale=1.0f;
    return b;
}
static int test_edits(void)
{
    const henka_world2d_config c={{0,0},0.01f,0.5f,0.01f,0.01f,1,8,0};
    henka_world2d_edit edits[4]={0};
    memset(&world,0,sizeof(world));
    edits[0].kind=HENKA_WORLD2D_BODY_UPSERT; edits[0].id=1; edits[0].value.body=body(1,0,0);
    edits[1].kind=HENKA_WORLD2D_BODY_UPSERT; edits[1].id=2; edits[1].value.body=body(2,2,0);
    edits[2].kind=HENKA_WORLD2D_JOINT_UPSERT; edits[2].id=9;
    edits[2].value.joint=(henka_world2d_joint){.id=9,.first_id=1,.second_id=2,.min_distance=2,.max_distance=2};
    OK(henka_world2d_apply_edits(&world,&scratch,&c,edits,3));
    CHECK(world.body_count==2U && world.joint_count==1U && world.tick==0U);
    saved=world;
    edits[0].kind=HENKA_WORLD2D_BODY_ERASE;
    CHECK(henka_world2d_apply_edits(&world,&scratch,&c,edits,1)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved,&world,sizeof(world))==0);
    edits[1].kind=HENKA_WORLD2D_JOINT_ERASE; edits[1].id=9;
    OK(henka_world2d_apply_edits(&world,&scratch,&c,edits,2));
    CHECK(world.body_count==1U && world.bodies[0].id==2U && world.joint_count==0U);
    memset(&world,0,sizeof(world)); world.body_count=HENKA_WORLD2D_MAX_BODIES;
    for (size_t i=0U;i<world.body_count;++i) world.bodies[i]=body((uint64_t)i+2U,(float)i*2,0);
    edits[0].kind=HENKA_WORLD2D_BODY_UPSERT; edits[0].id=1; edits[0].value.body=body(1,-2,0);
    saved=world;
    CHECK(henka_world2d_apply_edits(&world,&scratch,&c,edits,1)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(&world,&saved,sizeof(world))==0);
    edits[1].kind=HENKA_WORLD2D_BODY_ERASE; edits[1].id=65;
    OK(henka_world2d_apply_edits(&world,&scratch,&c,edits,2));
    CHECK(world.body_count==HENKA_WORLD2D_MAX_BODIES && world.bodies[0].id==1U &&
        world.bodies[world.body_count-1U].id==64U);
    edits[1].id=1U; saved=world;
    CHECK(henka_world2d_apply_edits(&world,&scratch,&c,edits,2)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&world,&saved,sizeof(world))==0);
    return 0;
}
static int test_queries(void)
{
    uint64_t ids[4]={0};
    henka_world2d_ray_hit hits[4],previous[4];
    size_t n;
    memset(&world,0,sizeof(world)); world.body_count=3;
    world.bodies[0]=body(1,2,0); world.bodies[1]=body(2,0,0); world.bodies[2]=body(3,0,0);
    world.bodies[2].trigger=true;
    OK(henka_world2d_box((henka_vec2){0.5f,0.5f},&world.bodies[0].shape));
    world.bodies[0].angle=0.7853981633974483f;
    OK(henka_world2d_pick(&world,(henka_vec2){0,0},1,true,NULL,0,&n)); CHECK(n==2U);
    ids[0]=99U;
    CHECK(henka_world2d_pick(&world,(henka_vec2){0,0},1,true,ids,1,&n)==HENKA_ERROR_LIMIT && ids[0]==99U);
    OK(henka_world2d_pick(&world,(henka_vec2){0.5f,0},1,false,ids,4,&n));
    CHECK(n==1U && ids[0]==2U);
    OK(henka_world2d_raycast(&world,(henka_vec2){-2,0},(henka_vec2){6,0},1,true,hits,4,&n));
    CHECK(n==3U && hits[0].id==2U && hits[1].id==3U && hits[2].id==1U);
    CHECK(fabs(hits[0].fraction-0.25)<1e-8 && hits[0].normal.x<-0.99f);
    CHECK(fabs(hits[2].fraction-(4.0-sqrt(0.5))/6.0)<1e-6);
    memcpy(previous,hits,sizeof(hits));
    CHECK(henka_world2d_raycast(&world,(henka_vec2){-2,0},(henka_vec2){6,0},1,true,hits,2,&n)==HENKA_ERROR_LIMIT);
    CHECK(n==3U && memcmp(previous,hits,sizeof(hits))==0);
    OK(henka_world2d_raycast(&world,(henka_vec2){0,0},(henka_vec2){3,0},1,false,hits,4,&n));
    CHECK(n==2U && hits[0].initial_overlap && hits[0].fraction==0.0 &&
        hits[0].normal.x==0.0f && hits[0].normal.y==0.0f);
    CHECK(henka_world2d_raycast(&world,(henka_vec2){0,0},(henka_vec2){0,0},1,true,hits,4,&n)==HENKA_ERROR_INVALID_ARGUMENT);
    return 0;
}
static int test_overlay(void)
{
    const henka_world2d_config c={{0,0},0.01f,0.5f,0.01f,0.01f,1,8,0};
    const henka_world2d_debug_config d={HENKA_WORLD2D_DEBUG_ALL,16,0.1f,0.25f};
    henka_world2d_overlay_config overlay={42,1000,0.02f,0,100,0,false};
    henka_world2d_debug_line lines[128],old[128];
    henka_sprite2d_item items[128],saved_items[128];
    henka_sprite2d_draw draws[128];
    henka_sprite2d_batch batches[128];
    henka_camera camera={0};
    const henka_camera2d_viewport viewport={640,480};
    size_t n,m,b;
    memset(&world,0,sizeof(world)); world.body_count=3; world.joint_count=1;
    world.bodies[0]=body(1,0,0); world.bodies[1]=body(2,1,0); world.bodies[2]=body(3,3,0);
    world.bodies[0].trigger=true;
    world.bodies[1].velocity.y=2;
    OK(henka_world2d_box((henka_vec2){0.5f,0.5f},&world.bodies[2].shape));
    world.joints[0]=(henka_world2d_joint){.id=1,.first_id=2,.second_id=3,.min_distance=2,.max_distance=2};
    OK(henka_world2d_debug_collect(&world,&c,&d,NULL,0,&n));
    CHECK(n==39U); /* 16+16+4 outlines, velocity, joint, contact. */
    memset(lines,0xa5,sizeof(lines)); memcpy(old,lines,sizeof(lines));
    CHECK(henka_world2d_debug_collect(&world,&c,&d,lines,n-1U,&m)==HENKA_ERROR_LIMIT);
    CHECK(m==n && memcmp(old,lines,sizeof(lines))==0);
    OK(henka_world2d_debug_collect(&world,&c,&d,lines,128,&n));
    CHECK(lines[0].kind==HENKA_WORLD2D_DEBUG_TRIGGER);
    CHECK(lines[n-1U].kind==HENKA_WORLD2D_DEBUG_CONTACT);
    OK(henka_world2d_debug_sprites(lines,n,&overlay,NULL,0,&m)); CHECK(m==n);
    memset(items,0xa5,sizeof(items)); memcpy(saved_items,items,sizeof(items));
    CHECK(henka_world2d_debug_sprites(lines,n,&overlay,items,m-1U,&m)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(saved_items,items,sizeof(items))==0);
    OK(henka_world2d_debug_sprites(lines,n,&overlay,items,128,&m));
    CHECK(m==n && items[0].entity_id==1000U && items[m-1U].entity_id==1000U+(uint64_t)m-1U);
    camera.position.z=10; camera.near_plane=0.1f; camera.far_plane=100;
    camera.movement_speed=5; camera.fast_movement_multiplier=2;
    OK(henka_camera2d_configure(&camera,viewport,(henka_vec2){1,0},8));
    OK(henka_sprite2d_prepare(&camera,viewport,items,m,draws,batches,128,&n,&b));
    CHECK(n==m && b==1U && batches[0].texture_key==42U);
    lines[0]=(henka_world2d_debug_line){{-20000,0},{20000,0},1,0,HENKA_WORLD2D_DEBUG_JOINT};
    OK(henka_world2d_debug_sprites(lines,1,&overlay,items,128,&m));
    CHECK(m==4U && fabsf(items[0].world.position.x+15000)<0.001f &&
        fabsf(items[3].world.position.x-15000)<0.001f);
    overlay.entity_id_base=UINT64_MAX;
    CHECK(henka_world2d_debug_sprites(lines,1,&overlay,items,128,&m)==HENKA_ERROR_LIMIT);
    return 0;
}
int main(void)
{
    if (test_edits() || test_queries() || test_overlay()) return 1;
    puts("Transactional physics authoring, shape picking, ray queries and debug sprite preparation passed");
    return 0;
}
