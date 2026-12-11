#include <henka/physics2d_world.h>
#include <henka/scene2d.h>
#include <henka/scene2d_runtime.h>
#include <henka/controller2d_scene.h>
#include "../engine/src/scene/scene_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"world2d line %d: %s\n",__LINE__,#x); return 1; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_world2d world,scratch,saved;
static henka_world2d_body body(uint64_t id,float x,float y,float inv)
{
    henka_world2d_body b={0};
    b.id=id; b.position=(henka_vec2){x,y}; b.inverse_mass=inv;
    b.inverse_inertia=inv; b.layer=b.mask=1; b.gravity_scale=1;
    b.friction=0.5f; b.shape.kind=HENKA_WORLD2D_CIRCLE; b.shape.radius=0.5f;
    return b;
}
static henka_world2d_config config(void)
{
    return (henka_world2d_config){{0,0},0.1f,0.5f,0.01f,0.01f,1,24,0};
}
static bool has_event(uint64_t a,uint64_t b,bool trigger,henka_world2d_event_kind kind)
{
    for (size_t i=0;i<world.event_count;++i)
        if (world.events[i].contact.first_id==a && world.events[i].contact.second_id==b &&
            world.events[i].contact.trigger==trigger && world.events[i].kind==kind) return true;
    return false;
}
static int test_ccd_and_events(void)
{
    henka_world2d_config c=config();
    memset(&world,0,sizeof(world));
    world.body_count=3;
    world.bodies[0]=body(1,-8,0,1);
    world.bodies[0].velocity.x=150;
    world.bodies[0].restitution=1;
    world.bodies[1]=body(2,0,0,0);
    world.bodies[1].restitution=1;
    OK(henka_world2d_box((henka_vec2){0.05f,3},&world.bodies[1].shape));
    world.bodies[2]=body(3,-4,0,0);
    world.bodies[2].trigger=true;
    OK(henka_world2d_box((henka_vec2){0.02f,3},&world.bodies[2].shape));
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[0].velocity.x < -149 && world.bodies[0].position.x < -0.55f);
    CHECK(has_event(1,2,false,HENKA_WORLD2D_BEGIN) && has_event(1,3,true,HENKA_WORLD2D_BEGIN));
    CHECK(world.tick==1);
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(has_event(1,2,false,HENKA_WORLD2D_END) && has_event(1,3,true,HENKA_WORLD2D_END));
    /* Dynamic circle/circle crossing must exchange momentum. */
    memset(&world,0,sizeof(world)); world.body_count=2;
    world.bodies[0]=body(1,-5,0,1); world.bodies[1]=body(2,5,0,1);
    world.bodies[0].velocity.x=100; world.bodies[1].velocity.x=-100;
    world.bodies[0].restitution=world.bodies[1].restitution=1;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[0].velocity.x < -99 && world.bodies[1].velocity.x >99);
    CHECK(fabsf(world.bodies[0].velocity.x+world.bodies[1].velocity.x)<0.001f);
    return 0;
}
static int test_kinematic_motion(void)
{
    henka_world2d_config c=config();
    memset(&world,0,sizeof(world));world.body_count=3;
    world.bodies[0]=body(1,-2,0,0);world.bodies[0].kinematic=true;
    world.bodies[1]=body(2,0,0,1);
    world.bodies[2]=body(3,-1,0,0);world.bodies[2].trigger=true;
    c.gravity.y=-10;c.sleep_ticks=10;
    world.bodies[1].gravity_scale=0;
    world.bodies[1].asleep=true;world.bodies[1].quiet_ticks=10;
    OK(henka_world2d_set_kinematic_velocity(&world,1,(henka_vec2){20,0},0));
    CHECK(henka_world2d_add_force(&world,1,(henka_vec2){1,0},(henka_vec2){0,0})!=HENKA_SUCCESS);
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(world.bodies[0].position.x)<0.001f && world.bodies[0].position.y==0 &&
        world.bodies[0].velocity.x==20 && world.bodies[1].position.x>=0.99f &&
        world.bodies[1].velocity.x>19.9f && !world.bodies[1].asleep);
    CHECK(has_event(1,2,false,HENKA_WORLD2D_BEGIN) && has_event(1,3,true,HENKA_WORLD2D_BEGIN));
    saved=world;
    CHECK(henka_world2d_set_kinematic_velocity(&world,2,(henka_vec2){1,0},0)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_world2d_set_kinematic_velocity(&world,1,(henka_vec2){NAN,0},0)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&world,&saved,sizeof(world))==0);
    OK(henka_world2d_set_kinematic_velocity(&world,1,(henka_vec2){0,0},2));
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(world.bodies[0].angle-0.2f)<0.001f && fabsf(world.bodies[0].position.x)<0.001f);
    /* Static/kinematic contact is observable, not a fictitious impulse
     * between two infinite masses. Explicit trajectory owners sweep it. */
    memset(&world,0,sizeof(world));world.body_count=2;
    world.bodies[0]=body(1,-2,0,0);world.bodies[0].kinematic=true;
    world.bodies[1]=body(2,0,0,0);
    OK(henka_world2d_set_kinematic_velocity(&world,1,(henka_vec2){40,0},0));
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(world.bodies[0].position.x-2.0f)<0.001f &&
        has_event(1,2,false,HENKA_WORLD2D_BEGIN));
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(has_event(1,2,false,HENKA_WORLD2D_END));
    return 0;
}
static int test_oneway_platform(void)
{
    henka_world2d_config c=config();
    memset(&world,0,sizeof(world));world.body_count=2;
    world.bodies[0]=body(1,0,0,0);
    OK(henka_world2d_box((henka_vec2){2,0.1f},&world.bodies[0].shape));
    world.bodies[0].one_way=true;
    world.bodies[1]=body(2,0,-2,1);
    world.bodies[1].velocity.y=40;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[1].position.y>1.99f && !world.contact_count);
    world.bodies[1].velocity.y=-40;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(world.bodies[1].position.y-0.6f)<0.002f &&
        fabsf(world.bodies[1].velocity.y)<0.001f && has_event(1,2,false,HENKA_WORLD2D_BEGIN));
    c.gravity.y=-10;c.sleep_ticks=8;c.dt=1.0f/60.0f;c.substeps=2;
    for (size_t i=0;i<60U;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(world.bodies[1].position.y-0.6f)<0.002f && world.bodies[1].asleep);
    /* A body crossing the plane beyond the top face may move under it,
     * without being snapped back up from the side. */
    world.bodies[1]=body(2,3,1,1);world.bodies[1].velocity=(henka_vec2){-20,-20};
    c=config();
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[1].position.y< -0.99f && !world.contact_count);
    /* Reverse ID order must preserve face direction and contact physics. */
    henka_world2d_body platform=world.bodies[0];platform.id=2;
    world.bodies[0]=body(1,0,2,1);world.bodies[0].velocity.y=-40;
    world.bodies[1]=platform;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(world.bodies[0].position.y-0.6f)<0.002f && has_event(1,2,false,HENKA_WORLD2D_BEGIN));
    world.bodies[1].angle=0.2f;saved=world;
    CHECK(henka_world2d_step(&world,&scratch,&c)==HENKA_ERROR_INVALID_ARGUMENT &&
        memcmp(&world,&saved,sizeof(world))==0);
    return 0;
}
static int test_shapes_and_angular(void)
{
    henka_world2d_config c=config();
    memset(&world,0,sizeof(world)); world.body_count=2;
    world.bodies[0]=body(1,-3,0.45f,1);
    world.bodies[0].velocity.x=20; world.bodies[0].restitution=0;
    world.bodies[1]=body(2,0,0,1);
    OK(henka_world2d_box((henka_vec2){0.6f,0.6f},&world.bodies[1].shape));
    c.substeps=8; c.dt=0.1f;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(has_event(1,2,false,HENKA_WORLD2D_BEGIN));
    CHECK(fabsf(world.bodies[1].angular_velocity)>0.1f);
    CHECK(fabsf(world.bodies[1].angle)>0.001f);
    /* Invalid concave or clockwise shapes must not publish even events. */
    world.bodies[1].shape.vertices[2]=(henka_vec2){0,0};
    saved=world;
    CHECK(henka_world2d_step(&world,&scratch,&c)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&world,&saved,sizeof(world))==0);
    return 0;
}
static int test_joint_and_sleep(void)
{
    henka_world2d_config c=config();
    memset(&world,0,sizeof(world)); world.body_count=2; world.joint_count=1;
    world.bodies[0]=body(1,0,0,0); world.bodies[1]=body(2,2,0,1);
    world.bodies[1].velocity.y=1;
    world.joints[0]=(henka_world2d_joint){.id=1,.first_id=1,.second_id=2,.min_distance=2,.max_distance=2};
    c.dt=1.0f/60.0f; c.substeps=4;
    for (int i=0;i<120;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(hypotf(world.bodies[1].position.x,world.bodies[1].position.y)-2)<0.005f);
    CHECK(fabsf(world.bodies[1].position.y)>0.1f);
    memset(&world,0,sizeof(world)); world.body_count=2;
    world.bodies[0]=body(1,0,-1,0);
    OK(henka_world2d_box((henka_vec2){10,1},&world.bodies[0].shape));
    world.bodies[1]=body(2,0,0.5f,1);
    c.gravity.y=-10; c.sleep_ticks=10; c.sleep_linear=0.02f;
    for (int i=0;i<60;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[1].asleep && world.bodies[1].velocity.y==0);
    CHECK(has_event(1,2,false,HENKA_WORLD2D_STAY));
    OK(henka_world2d_wake(&world,2));
    CHECK(!world.bodies[1].asleep && !world.bodies[1].quiet_ticks);
    for (int i=0;i<30;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[1].asleep);
    world.bodies[0]=world.bodies[1]; world.body_count=1;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(!world.bodies[0].asleep && world.bodies[0].velocity.y<0);
    CHECK(has_event(1,2,false,HENKA_WORLD2D_END));
    return 0;
}
static int test_scene_transaction(void)
{
    henka_scene* scene=NULL;
    henka_entity entities[2];
    henka_transform transform;
    henka_world2d_config c=config();
    uint64_t revision;
    memset(&world,0,sizeof(world)); world.body_count=2;
    world.bodies[0]=body(1,0,0,1); world.bodies[1]=body(2,0,0,1);
    world.bodies[0].velocity.x=1; world.bodies[1].velocity.y=2;
    OK(henka_scene_create(&scene));
    entities[0]=henka_scene_create_entity(scene); entities[1]=henka_scene_create_entity(scene);
    CHECK(entities[0] && entities[1]);
    transform=henka_transform_identity(); transform.position=(henka_vec3){4,0,3};
    OK(henka_scene_set_entity_transform(scene,entities[0],transform));
    transform.position=(henka_vec3){0,4,5};
    OK(henka_scene_set_entity_transform(scene,entities[1],transform));
    OK(henka_world2d_step_scene(scene,entities,2,&world,&scratch,&c));
    OK(henka_scene_get_entity_transform(scene,entities[0],&transform));
    CHECK(fabsf(transform.position.x-4.1f)<0.001f && transform.position.z==3);
    OK(henka_scene_get_entity_transform(scene,entities[1],&transform));
    CHECK(fabsf(transform.position.y-4.2f)<0.001f && transform.position.z==5);
    revision=henka_scene_get_render_revision(scene); saved=world;
    OK(henka_scene_set_entity_flags(scene,entities[1],HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED));
    revision=henka_scene_get_render_revision(scene);
    CHECK(henka_world2d_step_scene(scene,entities,2,&world,&scratch,&c)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_scene_get_render_revision(scene)==revision && memcmp(&world,&saved,sizeof(world))==0);
    henka_scene_destroy(scene);
    return 0;
}
static int test_face_manifold_and_islands(void)
{
    henka_world2d_config c=config();
    memset(&world,0,sizeof(world)); world.body_count=2;
    world.bodies[0]=body(1,0,-1,0);
    world.bodies[1]=body(2,0,4,1);
    OK(henka_world2d_box((henka_vec2){10,1},&world.bodies[0].shape));
    OK(henka_world2d_box((henka_vec2){0.5f,0.5f},&world.bodies[1].shape));
    world.bodies[1].velocity.y=-100; world.bodies[0].restitution=world.bodies[1].restitution=1;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[1].velocity.y>99 && fabsf(world.bodies[1].angular_velocity)<0.001f);
    /* A symmetrical two-point contact should support a box without
     * inventing angular motion or artificial lateral drift. */
    world.bodies[1].position=(henka_vec2){0,0.5f};
    world.bodies[1].velocity=(henka_vec2){0,0};
    world.bodies[1].angle=world.bodies[1].angular_velocity=0;
    world.bodies[0].restitution=world.bodies[1].restitution=0;
    c.dt=1.0f/60.0f; c.substeps=4; c.gravity.y=-10; c.sleep_ticks=12;
    for (int i=0;i<120;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[1].asleep && fabsf(world.bodies[1].angle)<0.001f);
    /* Joined free-floating island sleeps with zero gravity and remains
     * asleep across ticks. A manual wake propagates across the link. */
    memset(&world,0,sizeof(world)); world.body_count=2; world.joint_count=1;
    world.bodies[0]=body(1,0,0,1); world.bodies[1]=body(2,2,0,1);
    world.joints[0]=(henka_world2d_joint){.id=1,.first_id=1,.second_id=2,.min_distance=2,.max_distance=2};
    c.gravity.y=0; c.sleep_ticks=3;
    for (int i=0;i<6;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[0].asleep && world.bodies[1].asleep);
    OK(henka_world2d_wake(&world,1));
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(!world.bodies[0].asleep && !world.bodies[1].asleep);
    world.joint_count=0;
    for (int i=0;i<6;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[0].asleep && world.bodies[1].asleep);
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[0].asleep && world.bodies[1].asleep);
    return 0;
}
static int test_joint_families(void)
{
    henka_world2d_config c=config();
    c.dt=1.0f/60.0f; c.substeps=4;
    memset(&world,0,sizeof(world)); world.body_count=2; world.joint_count=1;
    world.bodies[0]=body(1,0,0,0); world.bodies[1]=body(2,1,0,1);
    world.bodies[0].mask=world.bodies[1].mask=0;
    world.joints[0]=(henka_world2d_joint){.id=1,.first_id=1,.second_id=2,
        .second_anchor={-1,0},.kind=HENKA_WORLD2D_REVOLUTE,
        .motor_speed=1,.max_motor_torque=20,.angle_limit=true,.min_angle=-0.25f,.max_angle=0.5f};
    for (int i=0;i<120;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[1].angle>0.45f && world.bodies[1].angle<0.505f);
    CHECK(hypotf(world.bodies[1].position.x-cosf(world.bodies[1].angle),
        world.bodies[1].position.y-sinf(world.bodies[1].angle))<0.005f);
    CHECK(fabsf(world.bodies[1].angular_velocity)<0.1f);
    /* Weld maintains both local anchor and relative orientation. */
    world.joints[0].kind=HENKA_WORLD2D_WELD;
    world.joints[0].reference_angle=world.bodies[1].angle;
    world.bodies[1].velocity=(henka_vec2){2,3}; world.bodies[1].angular_velocity=2;
    for (int i=0;i<20;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(world.bodies[1].angle-world.joints[0].reference_angle)<0.005f);
    CHECK(hypotf(world.bodies[1].position.x-cosf(world.bodies[1].angle),
        world.bodies[1].position.y-sinf(world.bodies[1].angle))<0.005f);
    /* Prismatic blocks transverse motion and rotation, permits signed
     * axial motion and stops at the configured end of its range. */
    world.bodies[1]=body(2,0,0,1); world.bodies[1].mask=0;
    world.bodies[1].velocity=(henka_vec2){2,4}; world.bodies[1].angular_velocity=3;
    world.joints[0]=(henka_world2d_joint){.id=1,.first_id=1,.second_id=2,
        .min_distance=-1,.max_distance=1,.kind=HENKA_WORLD2D_PRISMATIC,.local_axis={1,0}};
    for (int i=0;i<90;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.bodies[1].position.x>0.99f && world.bodies[1].position.x<1.005f);
    CHECK(fabsf(world.bodies[1].position.y)<0.005f && fabsf(world.bodies[1].angle)<0.005f);
    CHECK(fabsf(world.bodies[1].velocity.x)<0.001f);
    world.joints[0].local_axis=(henka_vec2){2,0}; saved=world;
    CHECK(henka_world2d_step(&world,&scratch,&c)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&world,&saved,sizeof(world))==0);
    return 0;
}
static int test_scene_link_lifecycle(void)
{
    henka_scene* scene=NULL;
    henka_scene* clone=NULL;
    henka_world2d_scene_link* link=NULL;
    henka_world2d_scene_link* other=NULL;
    henka_entity entities[1],replacement;
    henka_transform transform;
    henka_world2d_config c=config();
    henka_controller2d_config controller={HENKA_CONTROLLER2D_TOP_DOWN,{0.5f,0.5f},1,1,0,0,1,1,0,0};
    henka_controller2d_state state={0};
    henka_physics2d_motion motion={0};
    uint64_t revision;
    int result=1;
#define LINK_CHECK(x) do { if (!(x)) { fprintf(stderr,"scene link line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
    memset(&world,0,sizeof(world)); world.body_count=1;
    world.bodies[0]=body(1,0,0,1); world.bodies[0].velocity.x=1;
    LINK_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    entities[0]=henka_scene_create_entity(scene);
    LINK_CHECK(entities[0]!=HENKA_INVALID_ENTITY);
    LINK_CHECK(henka_scene_acquire_physics_link(scene)==HENKA_SUCCESS);
    LINK_CHECK(henka_world2d_scene_link_create(scene,entities,1,&world,&link)==HENKA_ERROR_INVALID_STATE && link==NULL);
    henka_scene_release_physics_link(scene);
    LINK_CHECK(henka_world2d_scene_link_create(scene,entities,1,&world,&link)==HENKA_SUCCESS && link!=NULL);
    LINK_CHECK(henka_scene_acquire_physics_link(scene)==HENKA_ERROR_INVALID_STATE);
    LINK_CHECK(henka_world2d_scene_link_create(scene,entities,1,&world,&other)==HENKA_ERROR_INVALID_STATE && other==NULL);
    saved=world; revision=henka_scene_get_render_revision(scene);
    LINK_CHECK(henka_world2d_step_scene(scene,entities,1,&world,&scratch,&c)==HENKA_ERROR_INVALID_STATE);
    LINK_CHECK(henka_controller2d_step_scene(scene,entities[0],&controller,NULL,0,
        (henka_controller2d_input){{1,0},false,false},0.1f,&state,&motion)==HENKA_ERROR_INVALID_STATE);
    LINK_CHECK(henka_scene_get_render_revision(scene)==revision && memcmp(&world,&saved,sizeof(world))==0);
    LINK_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&c)==HENKA_SUCCESS);
    LINK_CHECK(henka_scene_get_entity_transform(scene,entities[0],&transform)==HENKA_SUCCESS);
    LINK_CHECK(fabsf(transform.position.x-0.1f)<0.001f);
    LINK_CHECK(henka_scene_clone(scene,&clone)==HENKA_SUCCESS);
    LINK_CHECK(henka_scene_replace_contents(scene,clone)==HENKA_SUCCESS);
    LINK_CHECK(henka_scene_acquire_physics_link(scene)==HENKA_ERROR_INVALID_STATE);
    LINK_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&c)==HENKA_SUCCESS);
    henka_scene_destroy_entity(clone,entities[0]);
    LINK_CHECK(henka_scene_replace_contents_structural(scene,clone)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_scene_destroy(clone); clone=NULL;
    /* Body IDs cannot silently acquire a new entity after slot reuse. */
    henka_scene_destroy_entity(scene,entities[0]);
    replacement=henka_scene_create_entity(scene);
    LINK_CHECK(replacement!=HENKA_INVALID_ENTITY && replacement!=entities[0]);
    saved=world; revision=henka_scene_get_render_revision(scene);
    LINK_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&c)==HENKA_ERROR_INVALID_ARGUMENT);
    LINK_CHECK(henka_scene_get_render_revision(scene)==revision && memcmp(&world,&saved,sizeof(world))==0);
    henka_world2d_scene_link_destroy(link); link=NULL;
    LINK_CHECK(henka_scene_acquire_physics_link(scene)==HENKA_SUCCESS);
    henka_scene_release_physics_link(scene);
    entities[0]=replacement;
    LINK_CHECK(henka_world2d_scene_link_create(scene,entities,1,&world,&link)==HENKA_SUCCESS);
    henka_scene_destroy(scene); scene=NULL;
    LINK_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&c)==HENKA_ERROR_INVALID_STATE);
    result=0;
cleanup:
    if (clone) henka_scene_destroy(clone);
    henka_world2d_scene_link_destroy(other);
    henka_world2d_scene_link_destroy(link);
    if (scene) henka_scene_destroy(scene);
#undef LINK_CHECK
    return result;
}
static int test_clipped_manifold_and_rotation(void)
{
    henka_world2d_body a=body(1,0,-1,0),b=body(2,0,0.35f,1);
    henka_world2d_manifold hit,old;
    henka_world2d_config c=config();
    OK(henka_world2d_box((henka_vec2){4,1},&a.shape));
    OK(henka_world2d_box((henka_vec2){1,0.5f},&b.shape));
    b.angle=0.1f;
    OK(henka_world2d_measure_contact(&a,&b,&hit));
    CHECK(hit.separation<0 && hit.normal.y>0.99f && hit.point_count==2U);
    CHECK(fabsf(hit.points[0].x-hit.points[1].x)>1.5f);
    CHECK(fabsf(hit.points[0].y-hit.points[1].y)>0.05f);
    b.position.y=3; b.velocity.x=NAN; /* pose query ignores velocities */
    OK(henka_world2d_measure_contact(&a,&b,&hit));
    CHECK(hit.separation>1 && hit.point_count==0U);
    old=hit; b.shape.vertices[2]=(henka_vec2){0,0};
    CHECK(henka_world2d_measure_contact(&a,&b,&hit)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&old,&hit,sizeof(hit))==0);
    memset(&world,0,sizeof(world)); world.body_count=1;
    world.bodies[0]=body(1,0,0,1);
    OK(henka_world2d_box((henka_vec2){1,0.5f},&world.bodies[0].shape));
    world.bodies[0].angular_velocity=12;
    world.bodies[0].velocity=(henka_vec2){2,-3};
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(fabsf(world.bodies[0].angle-1.2f)<0.001f);
    CHECK(fabsf(world.bodies[0].position.x-0.2f)<0.001f &&
        fabsf(world.bodies[0].position.y+0.3f)<0.001f);
    /* Exhausting the angular subdivision budget remains transactional. */
    world.bodies[0].angular_velocity=1000;
    saved=world;
    CHECK(henka_world2d_step(&world,&scratch,&c)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(&world,&saved,sizeof(world))==0);
    return 0;
}
static int test_loads_and_sprite(void)
{
    henka_world2d_config c=config();
    henka_scene* scene=NULL;
    henka_world2d_scene_link* link=NULL;
    henka_entity entity;
    henka_scene_sprite2d sprite={{64,64,0,0,16,16,16.0f,{0.5f,0.5f},false,false,false},
        {1,1,1,1},42,0,0,0};
    henka_sprite2d_item item;
    henka_sprite2d_draw draw;
    henka_sprite2d_batch batch;
    henka_camera camera={0};
    const henka_camera2d_viewport viewport={640,480};
    henka_transform pose;
    size_t n,d,b;
    int result=1;
#define LOAD_CHECK(x) do { if (!(x)) { fprintf(stderr,"load/sprite line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
    memset(&world,0,sizeof(world)); world.body_count=1;
    world.bodies[0]=body(1,0,0,0.5f);
    world.bodies[0].inverse_inertia=2;
    c.substeps=4;
    LOAD_CHECK(henka_world2d_add_force(&world,1,(henka_vec2){4,0},(henka_vec2){0,1})==HENKA_SUCCESS);
    LOAD_CHECK(henka_world2d_add_torque(&world,1,5)==HENKA_SUCCESS);
    LOAD_CHECK(world.bodies[0].force.x==4 && world.bodies[0].torque==1);
    LOAD_CHECK(henka_world2d_add_impulse(&world,1,(henka_vec2){2,0},(henka_vec2){0,0})==HENKA_SUCCESS);
    LOAD_CHECK(henka_world2d_add_angular_impulse(&world,1,0.5f)==HENKA_SUCCESS);
    LOAD_CHECK(world.bodies[0].velocity.x==1 && world.bodies[0].angular_velocity==1);
    saved=world;
    LOAD_CHECK(henka_world2d_add_force(&world,1,(henka_vec2){100000,0},(henka_vec2){0,0})==HENKA_ERROR_NUMERIC_RANGE);
    LOAD_CHECK(memcmp(&world,&saved,sizeof(world))==0);
    LOAD_CHECK(henka_world2d_add_impulse(&world,1,(henka_vec2){NAN,0},(henka_vec2){0,0})==HENKA_ERROR_INVALID_ARGUMENT);
    LOAD_CHECK(memcmp(&world,&saved,sizeof(world))==0);
    LOAD_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    entity=henka_scene_create_entity(scene);
    LOAD_CHECK(entity!=HENKA_INVALID_ENTITY);
    LOAD_CHECK(henka_scene_set_entity_sprite2d(scene,entity,&sprite)==HENKA_SUCCESS);
    LOAD_CHECK(henka_world2d_scene_link_create(scene,&entity,1,&world,&link)==HENKA_SUCCESS);
    { henka_world2d_config invalid=c; invalid.substeps=0;
      LOAD_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&invalid)==HENKA_ERROR_INVALID_ARGUMENT);
      LOAD_CHECK(memcmp(&world,&saved,sizeof(world))==0); }
    LOAD_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&c)==HENKA_SUCCESS);
    LOAD_CHECK(fabsf(world.bodies[0].velocity.x-1.2f)<0.001f &&
        fabsf(world.bodies[0].angular_velocity-1.2f)<0.001f);
    LOAD_CHECK(world.bodies[0].force.x==0 && world.bodies[0].torque==0);
    LOAD_CHECK(henka_scene_get_entity_transform(scene,entity,&pose)==HENKA_SUCCESS);
    LOAD_CHECK(fabsf(pose.position.x-0.1125f)<0.001f);
    LOAD_CHECK(henka_scene_collect_sprite2d(scene,&item,1,&n)==HENKA_SUCCESS && n==1);
    LOAD_CHECK(item.entity_id==entity && item.world.position.x==pose.position.x);
    camera.position.z=10; camera.near_plane=0.1f; camera.far_plane=100;
    camera.movement_speed=5; camera.fast_movement_multiplier=2;
    LOAD_CHECK(henka_camera2d_configure(&camera,viewport,(henka_vec2){0,0},6)==HENKA_SUCCESS);
    LOAD_CHECK(henka_sprite2d_prepare(&camera,viewport,&item,1,&draw,&batch,1,&d,&b)==HENKA_SUCCESS && d==1 && b==1);
    LOAD_CHECK(fabsf((draw.vertices[0].position.x+draw.vertices[2].position.x)*0.5f-pose.position.x)<0.001f);
    LOAD_CHECK(fabsf(draw.vertices[0].position.y-draw.vertices[1].position.y)>0.05f);
    LOAD_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&c)==HENKA_SUCCESS);
    LOAD_CHECK(fabsf(world.bodies[0].velocity.x-1.2f)<0.001f &&
        fabsf(world.bodies[0].angular_velocity-1.2f)<0.001f);
    result=0;
cleanup:
    henka_world2d_scene_link_destroy(link);
    if (scene) henka_scene_destroy(scene);
#undef LOAD_CHECK
    return result;
}
static bool circle_sweep_oracle(const henka_world2d_body* a,const henka_world2d_body* b,float seconds)
{
    double ax=a->position.x,ay=a->position.y,bx=b->position.x,by=b->position.y;
    double ex=ax+(double)a->velocity.x*seconds,ey=ay+(double)a->velocity.y*seconds;
    double fx=bx+(double)b->velocity.x*seconds,fy=by+(double)b->velocity.y*seconds;
    double radius=a->shape.radius+b->shape.radius+0.0002;
    return (a->inverse_mass>0 || b->inverse_mass>0 || a->trigger || b->trigger) &&
        (a->layer&b->mask)!=0U && (b->layer&a->mask)!=0U &&
        fmin(ax,ex)-fmax(bx,fx)<=radius && fmin(bx,fx)-fmax(ax,ex)<=radius &&
        fmin(ay,ey)-fmax(by,fy)<=radius && fmin(by,fy)-fmax(ay,ey)<=radius;
}
static int test_convex_broadphase(void)
{
    static henka_physics2d_pair pairs[HENKA_WORLD2D_MAX_CONTACTS];
    size_t count,required;
    memset(&world,0,sizeof(world)); world.body_count=HENKA_WORLD2D_MAX_BODIES;
    for (size_t i=0U;i<world.body_count;++i)
    {
        henka_world2d_body* b=&world.bodies[i];
        *b=body((uint64_t)i+1U,(float)((i*37U)%19U)-9,(float)((i*11U)%13U)-6.0f,i%7U ? 1.0f : 0.0f);
        if (b->inverse_mass) b->velocity=(henka_vec2){(float)((i*3U)%11U)-5,(float)((i*5U)%9U)-4};
        if (i%5U==0U) b->mask=0;
        if (i%3U==0U) b->trigger=true;
    }
    for (size_t pass=0U;pass<2U;++pass)
    {
        float seconds=pass ? 0.1f : 0.0f;
        OK(henka_world2d_broadphase(&world,seconds,NULL,0,&required));
        CHECK(required>0U && required<HENKA_WORLD2D_MAX_CONTACTS);
        pairs[0]=(henka_physics2d_pair){90,99};
        CHECK(henka_world2d_broadphase(&world,seconds,pairs,required-1U,&count)==HENKA_ERROR_LIMIT);
        CHECK(count==required && pairs[0].first_id==90 && pairs[0].second_id==99);
        OK(henka_world2d_broadphase(&world,seconds,pairs,HENKA_WORLD2D_MAX_CONTACTS,&count));
        CHECK(count==required);
        count=0U;
        for (size_t i=0U;i<world.body_count;++i)
            for (size_t j=i+1U;j<world.body_count;++j)
                if (circle_sweep_oracle(&world.bodies[i],&world.bodies[j],seconds))
                {
                    CHECK(count<required && pairs[count].first_id==world.bodies[i].id &&
                        pairs[count].second_id==world.bodies[j].id);
                    ++count;
                }
        CHECK(count==required);
    }
    for (size_t i=0U;i<world.body_count;++i) world.bodies[i]=body((uint64_t)i+1U,0,0,1);
    OK(henka_world2d_broadphase(&world,0,pairs,HENKA_WORLD2D_MAX_CONTACTS,&count));
    CHECK(count==HENKA_WORLD2D_MAX_CONTACTS && pairs[count-1U].second_id==HENKA_WORLD2D_MAX_BODIES);
    for (size_t i=0U;i<world.body_count;++i) world.bodies[i].position.x=(float)i*10;
    OK(henka_world2d_broadphase(&world,0,pairs,HENKA_WORLD2D_MAX_CONTACTS,&count));
    CHECK(count==0U);
    world.bodies[0].velocity.x=100;
    OK(henka_world2d_broadphase(&world,0.1f,pairs,HENKA_WORLD2D_MAX_CONTACTS,&count));
    CHECK(count==1U && pairs[0].first_id==1 && pairs[0].second_id==2);
    world.bodies[1].id=1;
    CHECK(henka_world2d_broadphase(&world,0,pairs,HENKA_WORLD2D_MAX_CONTACTS,&count)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(count==1U && pairs[0].first_id==1 && pairs[0].second_id==2);
    return 0;
}
static bool mass_near(double a,double b)
{
    return fabs(a-b)<=1e-10*fmax(1.0,fabs(b));
}
static int test_mass_properties_and_cast(void)
{
    henka_world2d_shape circle={.kind=HENKA_WORLD2D_CIRCLE,.radius=2};
    henka_world2d_mass_properties m,old;
    const double pi=3.14159265358979323846;
    henka_world2d_body a=body(1,-5,0,1),b=body(2,5,0,1);
    henka_world2d_cast_result hit,reverse,previous;
    OK(henka_world2d_shape_mass(&circle,3,&m));
    CHECK(mass_near(m.area,4*pi) && mass_near(m.mass,12*pi) &&
        mass_near(m.inertia_centroid,24*pi) && m.inertia_origin==m.inertia_centroid);
    for (int x=1;x<=20;++x)
        for (int y=1;y<=20;++y)
            for (int d=1;d<=4;++d)
            {
                float w=(float)x,h=(float)y,ox=w*0.25f,oy=h*0.125f;
                henka_world2d_shape p={.kind=HENKA_WORLD2D_POLYGON,.vertex_count=4,
                    .vertices={{ox-w,oy-h},{ox+w,oy-h},{ox+w,oy+h},{ox-w,oy+h}}};
                double mass=4.0*w*h*d,ic=mass*((double)w*w+(double)h*h)/3.0;
                OK(henka_world2d_shape_mass(&p,d,&m));
                CHECK(mass_near(m.mass,mass) && mass_near(m.inertia_centroid,ic) &&
                    mass_near(m.inertia_origin,ic+mass*((double)ox*ox+(double)oy*oy)));
                CHECK(m.centroid.x==ox && m.centroid.y==oy);
            }
    {
        henka_world2d_shape triangle={.kind=HENKA_WORLD2D_POLYGON,.vertex_count=3,
            .vertices={{-1,-1},{3,-1},{-1,2}}};
        OK(henka_world2d_shape_mass(&triangle,2,&m));
        CHECK(mass_near(m.mass,12) && mass_near(m.inertia_centroid,12.0*25/18));
        CHECK(fabs((double)m.centroid.x-1.0/3.0)<1e-7 && fabs(m.centroid.y)<1e-7);
        memcpy(&old,&m,sizeof(m));
        CHECK(henka_world2d_shape_mass(&triangle,NAN,&m)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(memcmp(&old,&m,sizeof(m))==0);
        triangle.vertices[2]=(henka_vec2){0,0};
        CHECK(henka_world2d_shape_mass(&triangle,1,&m)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(memcmp(&old,&m,sizeof(m))==0);
    }
    a.velocity.x=100; b.velocity.x=-100;
    /* Relative speed 200, initial gap 9; contact skin permits a slightly
     * earlier result. Query does not depend on mass or layer masks. */
    a.mask=b.mask=0;
    OK(henka_world2d_cast_pair(&a,&b,0.1f,&hit));
    CHECK(hit.hit && fabs(hit.time-0.045)<1e-5 && hit.manifold.normal.x>0.99f &&
        hit.manifold.point_count==1U);
    OK(henka_world2d_cast_pair(&b,&a,0.1f,&reverse));
    CHECK(reverse.hit && fabs(reverse.time-hit.time)<1e-8 && reverse.manifold.normal.x<-0.99f);
    OK(henka_world2d_cast_pair(&a,&b,0.01f,&hit));
    CHECK(!hit.hit && hit.time==(double)0.01f && hit.manifold.point_count==0U);
    b.position=(henka_vec2){-4.5f,0};
    OK(henka_world2d_cast_pair(&a,&b,0.0f,&hit));
    CHECK(hit.hit && hit.time==0.0 && hit.manifold.separation<0.0f);
    memcpy(&previous,&hit,sizeof(hit));
    a.velocity.x=NAN;
    CHECK(henka_world2d_cast_pair(&a,&b,0.1f,&hit)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&previous,&hit,sizeof(hit))==0);
    return 0;
}
static int test_event_capacity_and_kind_change(void)
{
    henka_world2d_config c=config();
    c.iterations=1;
    memset(&world,0,sizeof(world));
    world.body_count=HENKA_WORLD2D_MAX_BODIES;
    for (size_t i=0U;i<world.body_count;++i)
    {
        world.bodies[i]=body((uint64_t)i+1U,0,0,0);
        world.bodies[i].trigger=true;
    }
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.contact_count==HENKA_WORLD2D_MAX_CONTACTS &&
        world.event_count==HENKA_WORLD2D_MAX_CONTACTS);
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.event_count==HENKA_WORLD2D_MAX_CONTACTS);
    for (size_t i=0U;i<world.event_count;++i)
        CHECK(world.events[i].kind==HENKA_WORLD2D_STAY && world.events[i].contact.trigger);
    /* Replacing all IDs produces the exact worst-case event count, not
     * just a dense contact set. Previous IDs may legitimately be absent. */
    for (size_t i=0U;i<world.body_count;++i) world.bodies[i].id+=(uint64_t)HENKA_WORLD2D_MAX_BODIES;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.event_count==HENKA_WORLD2D_MAX_EVENTS);
    for (size_t i=0U;i<HENKA_WORLD2D_MAX_CONTACTS;++i)
    {
        CHECK(world.events[i].kind==HENKA_WORLD2D_END);
        CHECK(world.events[i+HENKA_WORLD2D_MAX_CONTACTS].kind==HENKA_WORLD2D_BEGIN);
    }
    memset(&world,0,sizeof(world)); world.body_count=2;
    world.bodies[0]=body(1,0,0,0); world.bodies[0].trigger=true;
    world.bodies[1]=body(2,1,0,1);
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(has_event(1,2,true,HENKA_WORLD2D_BEGIN));
    world.bodies[0].trigger=false;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.event_count==2U && world.events[0].kind==HENKA_WORLD2D_END &&
        world.events[0].contact.trigger && world.events[1].kind==HENKA_WORLD2D_BEGIN &&
        !world.events[1].contact.trigger);
    world.tick=UINT64_MAX; saved=world;
    CHECK(henka_world2d_step(&world,&scratch,&c)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(&saved,&world,sizeof(world))==0);
    return 0;
}
static int test_warm_contacts(void)
{
    henka_world2d_config c=config(),restored={0};
    static henka_world2d copy;
    static unsigned char checkpoint[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES],again[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES];
    size_t n,m;
    memset(&world,0,sizeof(world)); world.body_count=3;
    world.bodies[0]=body(1,0,-1,0);
    OK(henka_world2d_box((henka_vec2){10,1},&world.bodies[0].shape));
    world.bodies[1]=body(2,0,0.5f,1); world.bodies[2]=body(3,0,1.5f,1);
    c.gravity.y=-10; c.dt=0.01f; c.substeps=1; c.iterations=12;
    OK(henka_world2d_set_warm_start(&world,true));
    for (int i=0;i<100;++i) OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.warm_count>0U && world.warm_count<=2U);
    CHECK(fabsf(world.bodies[1].position.y-0.5f)<0.005f &&
        fabsf(world.bodies[2].position.y-1.5f)<0.005f);
    CHECK(fabsf(world.bodies[1].velocity.y)<0.02f && fabsf(world.bodies[2].velocity.y)<0.02f);
    OK(henka_world2d_checkpoint_encode(&world,&c,checkpoint,sizeof(checkpoint),&n));
    OK(henka_world2d_checkpoint_decode(checkpoint,n,&copy,&scratch,&restored));
    for (int i=0;i<30;++i)
    {
        OK(henka_world2d_step(&world,&scratch,&c));
        OK(henka_world2d_step(&copy,&scratch,&restored));
        OK(henka_world2d_checkpoint_encode(&world,&c,checkpoint,sizeof(checkpoint),&n));
        OK(henka_world2d_checkpoint_encode(&copy,&restored,again,sizeof(again),&m));
        CHECK(n==m && memcmp(checkpoint,again,n)==0);
    }
    /* Change geometry/identity and time step. Removed support must not
     * transfer its accumulated impulses to a distant or new contact. */
    world.bodies[1].position.y=10; world.bodies[1].id=4;
    world.bodies[2].position.y=20; world.bodies[2].id=5;
    world.bodies[1].velocity=(henka_vec2){0,0}; world.bodies[2].velocity=(henka_vec2){0,0};
    c.dt=0.02f;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.warm_count==0U && fabsf(world.bodies[1].velocity.y+0.2f)<0.001f);
    OK(henka_world2d_set_warm_start(&world,false));
    CHECK(!world.warm_enabled && world.warm_count==0U && world.warm_dt==0.0f);
    return 0;
}
static int test_scene_checkpoint_restore(void)
{
    static henka_world2d candidate,snapshot;
    static unsigned char bytes[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES];
    henka_world2d_config c=config(),restored=config(),old;
    henka_scene* scene=NULL;
    henka_world2d_scene_link* link=NULL;
    henka_entity entities[2];
    henka_transform transform,before[2];
    henka_scene2d_transform pose={{0,0},0,{1,1},7};
    size_t size=0U;
    uint64_t revision;
    int result=1;
#define RESTORE_CHECK(x) do { if (!(x)) { fprintf(stderr,"scene checkpoint line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
    memset(&world,0,sizeof(world)); world.body_count=2;
    world.bodies[0]=body(1,0,0,0); world.bodies[1]=body(2,3,0,1);
    RESTORE_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    for (size_t i=0U;i<2U;++i)
    {
        entities[i]=henka_scene_create_entity(scene);
        RESTORE_CHECK(entities[i]!=HENKA_INVALID_ENTITY);
        pose.position=world.bodies[i].position;
        RESTORE_CHECK(henka_scene2d_transform_encode(&pose,&transform)==HENKA_SUCCESS);
        RESTORE_CHECK(henka_scene_set_entity_transform(scene,entities[i],transform)==HENKA_SUCCESS);
    }
    RESTORE_CHECK(henka_world2d_scene_link_create(scene,entities,2,&world,&link)==HENKA_SUCCESS);
    pose.position=(henka_vec2){6,2};
    RESTORE_CHECK(henka_scene2d_transform_encode(&pose,&transform)==HENKA_SUCCESS);
    RESTORE_CHECK(henka_scene_set_entity_transform(scene,entities[1],transform)==HENKA_SUCCESS);
    saved=world; revision=henka_scene_get_render_revision(scene);
    RESTORE_CHECK(henka_world2d_scene_link_snapshot(link,&world,&c,&snapshot)==HENKA_SUCCESS);
    RESTORE_CHECK(snapshot.bodies[1].position.x==6.0f && snapshot.bodies[1].position.y==2.0f &&
        memcmp(&world,&saved,sizeof(world))==0 && henka_scene_get_render_revision(scene)==revision);
    snapshot.bodies[0].position=(henka_vec2){-3,-2}; snapshot.bodies[1].position=(henka_vec2){4,1};
    snapshot.bodies[1].velocity.x=2; snapshot.tick=42U; restored.dt=0.05f;
    RESTORE_CHECK(henka_world2d_checkpoint_encode(&snapshot,&restored,bytes,sizeof(bytes),&size)==HENKA_SUCCESS);
    RESTORE_CHECK(henka_world2d_checkpoint_decode(bytes,size,&candidate,&scratch,&restored)==HENKA_SUCCESS);
    RESTORE_CHECK(henka_world2d_scene_link_restore(link,&world,&c,&candidate,&restored)==HENKA_SUCCESS);
    RESTORE_CHECK(world.tick==42U && c.dt==0.05f);
    for (size_t i=0U;i<2U;++i)
    {
        RESTORE_CHECK(henka_scene_get_entity_transform(scene,entities[i],&before[i])==HENKA_SUCCESS);
        RESTORE_CHECK(before[i].position.x==world.bodies[i].position.x &&
            before[i].position.y==world.bodies[i].position.y && before[i].position.z==7.0f);
    }
    RESTORE_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&c)==HENKA_SUCCESS);
    RESTORE_CHECK(world.tick==43U && fabsf(world.bodies[1].position.x-4.1f)<0.001f &&
        world.bodies[0].position.x==-3.0f);
    saved=world; old=c; revision=henka_scene_get_render_revision(scene);
    RESTORE_CHECK(henka_scene_get_entity_transform(scene,entities[0],&before[0])==HENKA_SUCCESS);
    RESTORE_CHECK(henka_scene_get_entity_transform(scene,entities[1],&before[1])==HENKA_SUCCESS);
    candidate.bodies[1].id=9U;
    RESTORE_CHECK(henka_world2d_scene_link_restore(link,&world,&c,&candidate,&restored)==HENKA_ERROR_INVALID_STATE);
    candidate.bodies[1].id=2U;
    /* Exhaust revision capacity: neither body can be partially published. */
    scene->render_revision=UINT64_MAX;
    RESTORE_CHECK(henka_world2d_scene_link_restore(link,&world,&c,&candidate,&restored)==HENKA_ERROR_LIMIT);
    RESTORE_CHECK(memcmp(&world,&saved,sizeof(world))==0 && memcmp(&c,&old,sizeof(c))==0);
    for (size_t i=0U;i<2U;++i)
    {
        RESTORE_CHECK(henka_scene_get_entity_transform(scene,entities[i],&transform)==HENKA_SUCCESS);
        RESTORE_CHECK(transform.position.x==before[i].position.x && transform.position.y==before[i].position.y);
    }
    scene->render_revision=revision;
    henka_scene_destroy_entity(scene,entities[1]);
    snapshot=saved;
    RESTORE_CHECK(henka_world2d_scene_link_snapshot(link,&world,&c,&snapshot)==HENKA_ERROR_INVALID_ARGUMENT);
    RESTORE_CHECK(memcmp(&snapshot,&saved,sizeof(snapshot))==0);
    result=0;
cleanup:
    henka_world2d_scene_link_destroy(link);
    if (scene) henka_scene_destroy(scene);
#undef RESTORE_CHECK
    return result;
}
int main(void)
{
    if (test_ccd_and_events() || test_kinematic_motion() || test_oneway_platform() || test_shapes_and_angular() || test_joint_and_sleep() || test_scene_transaction() || test_face_manifold_and_islands() || test_joint_families() || test_scene_link_lifecycle() || test_clipped_manifold_and_rotation() || test_loads_and_sprite() || test_convex_broadphase() || test_mass_properties_and_cast() || test_event_capacity_and_kind_change() || test_warm_contacts() || test_scene_checkpoint_restore()) return 1;
    puts("Convex rigid bodies, CCD, angular response, distance joints, events, sleep and scene transactions passed");
    return 0;
}
