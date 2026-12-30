#include "test_suite.h"
#include <henka/physics.h>
#include <henka/memory.h>
#include <string.h>
#include <henka/scene.h>
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/scene/scene_internal.h"

int g_henka_test_failures=0;

static henka_physics_body_desc henka_test_physics_body(
    henka_physics_body_type type,
    henka_physics_collider_desc collider,
    henka_vec3 position)
{
    henka_physics_body_desc desc = {0};
    desc.type = type;
    desc.transform = henka_transform_identity();
    desc.transform.position = position;
    desc.mass = 1.0f;
    desc.material = henka_physics_material_default();
    desc.collider = collider;
    return desc;
}

static size_t henka_test_count_pair_events(
    const henka_physics_world* world,
    henka_physics_event_type type,
    henka_physics_body_id first,
    henka_physics_body_id second)
{
    size_t index;
    size_t count;
    size_t matching_count;
    const henka_physics_event* events;

    events = henka_physics_world_get_events(world, &count);
    matching_count = 0U;
    for (index = 0U; index < count; ++index)
    {
        if (events[index].type == type &&
            ((events[index].contact.body_a == first &&
                events[index].contact.body_b == second) ||
                (events[index].contact.body_a == second &&
                    events[index].contact.body_b == first)))
        {
            ++matching_count;
        }
    }
    return matching_count;
}

/* A light dynamic sphere receives a genuine rotating-OBB impact. The
 * following conservative angular witness is already separating. Do not
 * discard the original contact event or refuse the entire fixed tick. */
static void henka_test_physics_angular_separating_impact(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    for (unsigned floor=0;floor<2;++floor)
    for (unsigned reverse=0;reverse<2;++reverse)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id ball,rod,field;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,1.f/60.f)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
        if (floor)
        {
            henka_physics_body_desc d=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
                henka_physics_collider_box((henka_vec3){.495f,.01f,.84f}),(henka_vec3){0,-.01f,0});
            d.material.restitution=.15f;d.collider.layer=4;d.collider.mask=1;
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&field)==HENKA_SUCCESS);
        }
        else HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        henka_physics_body_desc b=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(.0175f),(henka_vec3){0,.0175f,-.055f});
        b.mass=.022f;b.material.restitution=.35f;b.collider.layer=1;b.collider.mask=2|4;
        henka_physics_body_desc r=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
            henka_physics_collider_oriented_box((henka_vec3){.024f,.086f,.025f}),(henka_vec3){0,.098f,0});
        r.material.restitution=.4f;r.collider.layer=2;r.collider.mask=1;
        if (reverse)
        {
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&r,&rod)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&ball)==HENKA_SUCCESS);
        }
        else
        {
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&ball)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&r,&rod)==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,rod,(henka_vec3){8,0,0})==HENKA_SUCCESS);
        unsigned enter=0,exit=0;
        for (unsigned tick=0;tick<20;++tick)
        {
            HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
            enter+=(unsigned)henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,rod,ball);
            exit+=(unsigned)henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_EXIT,rod,ball);
        }
        henka_physics_body_state state;
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ball,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(state.transform.position.z<-.15f && state.linear_velocity.z<-.1f);
        HENKA_TEST_ASSERT(enter==1U && exit==1U);
        printf("Rotating impact floor=%u reverse=%u z=%.6f vz=%.6f events=%u/%u\n",
            floor,reverse,(double)state.transform.position.z,(double)state.linear_velocity.z,enter,exit);
        henka_physics_world_destroy(w);
    }
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

/* A new, unobserved overlap must not be accepted merely because projected
 * translation is outward. Inward and tangent cases remain fail-closed. */
static void henka_test_physics_angular_unproven_separation(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    for (unsigned case_index=0;case_index<3;++case_index)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id rod,ball;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,1.f/60.f)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
        henka_physics_body_desc r=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
            henka_physics_collider_oriented_box((henka_vec3){.024f,.086f,.025f}),(henka_vec3){0,.098f,0});
        r.angular_velocity=(henka_vec3){0,0,8};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&r,&rod)==HENKA_SUCCESS);
        henka_physics_body_desc b=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(.0175f),(henka_vec3){0,.098f,case_index==0?.04249f:case_index==1?.035f:.04249f});
        b.linear_velocity.z=case_index==2?0.f:2.f;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&ball)==HENKA_SUCCESS);
        henka_physics_body_state before,after;
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ball,&before)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_ERROR_LIMIT);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ball,&after)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&before,&after,sizeof(before))==0);
        size_t count=0;
        (void)henka_physics_world_get_events(w,&count);
        HENKA_TEST_ASSERT(count==0);
        henka_physics_world_destroy(w);
    }
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

/* The proof is scoped to the current velocity segment. A real rail
 * blocks the sphere, reverses it, and leads to a second rod contact.
 * A nearer rail can make the later contact uncertifiable; that tick
 * must roll back rather than reuse the earlier separating proof. */
static void henka_test_physics_angular_recontact(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    for (unsigned tight=0;tight<2;++tight)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id rail,ball,rod;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,1.f/60.f)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
        const float end=tight?-.101f:-.115f;
        henka_physics_body_desc d=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_box((henka_vec3){.495f,.2f,.01f}),(henka_vec3){0,.04f,end});
        d.material.restitution=.8f;d.collider.layer=4;d.collider.mask=1;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&rail)==HENKA_SUCCESS);
        d=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(.0175f),(henka_vec3){0,.0175f,-.055f});
        d.mass=.022f;d.material.restitution=.35f;d.collider.layer=1;d.collider.mask=2|4;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&ball)==HENKA_SUCCESS);
        d=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
            henka_physics_collider_oriented_box((henka_vec3){.024f,.086f,.025f}),(henka_vec3){0,.098f,0});
        d.material.restitution=.4f;d.collider.layer=2;d.collider.mask=1;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&rod)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,rod,(henka_vec3){8,0,0})==HENKA_SUCCESS);
        unsigned strikes=0,rail_hits=0;
        bool failed=false;
        for (unsigned tick=0;tick<8;++tick)
        {
            henka_physics_body_state before,after,rod_before,rod_after;
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ball,&before)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,rod,&rod_before)==HENKA_SUCCESS);
            size_t event_count=0;
            const henka_physics_event* prior=henka_physics_world_get_events(w,&event_count);
            henka_physics_event saved[4];
            HENKA_TEST_ASSERT(event_count<=4);
            if (event_count) memcpy(saved,prior,event_count*sizeof(*saved));
            const henka_result result=henka_physics_world_step_fixed(w);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ball,&after)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,rod,&rod_after)==HENKA_SUCCESS);
            if (result!=HENKA_SUCCESS)
            {
                size_t after_count=0;
                const henka_physics_event* events=henka_physics_world_get_events(w,&after_count);
                HENKA_TEST_ASSERT(tight && result==HENKA_ERROR_LIMIT && rail_hits==1U && strikes==1U);
                HENKA_TEST_ASSERT(memcmp(&before,&after,sizeof(before))==0 &&
                    memcmp(&rod_before,&rod_after,sizeof(rod_before))==0);
                HENKA_TEST_ASSERT(after_count==event_count && (!after_count ||
                    memcmp(saved,events,after_count*sizeof(*saved))==0));
                failed=true;break;
            }
            strikes+=(unsigned)henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,rod,ball);
            const unsigned hit=(unsigned)henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,rail,ball);
            rail_hits+=hit;
            HENKA_TEST_ASSERT(after.transform.position.z>=end+.01f+.0175f-.0001f);
            if (hit) HENKA_TEST_ASSERT(after.linear_velocity.z>0);
        }
        HENKA_TEST_ASSERT(rail_hits==1U && (tight?failed:(!failed && strikes==2U)));
        printf("Rail recontact tight=%u strikes=%u rail=%u rollback=%d\n",tight,strikes,rail_hits,failed);
        henka_physics_world_destroy(w);
    }
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

/* A rod consists of multiple linked bodies. Their requested motor
 * velocities and native step must share a single publication transaction. */
static void henka_test_physics_kinematic_drive_batch(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_physics_world* w=NULL;
    henka_scene* scene=NULL;
    henka_physics_body_id ids[3]={0};
    henka_entity nodes[2]={0};
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,.0166666667f)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
    for(unsigned i=0;i<2;++i)
    {
        nodes[i]=henka_scene_create_entity_named(scene,"Rod figure");
        HENKA_TEST_ASSERT(nodes[i]!=HENKA_INVALID_ENTITY);
        henka_physics_body_desc d=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
            henka_physics_collider_oriented_box((henka_vec3){.024f,.086f,.025f}),(henka_vec3){(float)i*.3f,.098f,0});
        d.linked_scene=scene;d.linked_entity=nodes[i];d.collider.layer=2;d.collider.mask=1;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&ids[i])==HENKA_SUCCESS);
    }
    henka_physics_body_desc d=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(.0175f),(henka_vec3){0,.098f,.04249f});
    d.mass=.022f;d.collider.layer=1;d.collider.mask=2;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&ids[2])==HENKA_SUCCESS);
    henka_physics_kinematic_drive commands[]={
        {ids[0],{0,0,-.04f},{0,0,8}}, {ids[1],{0,0,-.04f},{0,0,8}}};
    henka_physics_body_state before[3],after[3];
    henka_transform pose[2],new_pose;
    for(unsigned i=0;i<3;++i)
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&before[i])==HENKA_SUCCESS);
    for(unsigned i=0;i<2;++i)
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,nodes[i],&pose[i])==HENKA_SUCCESS);
    const uint64_t render_revision=scene->render_revision,content_revision=scene->content_revision;
    henka_physics_kinematic_drive invalid[]={commands[0],commands[0]};
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed_kinematic_drives(w,invalid,2)==HENKA_ERROR_INVALID_ARGUMENT);
    invalid[1]=commands[1];invalid[1].body=ids[2];
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed_kinematic_drives(w,invalid,2)==HENKA_ERROR_INVALID_ARGUMENT);
    invalid[1]=commands[1];invalid[1].linear_velocity.x=NAN;
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed_kinematic_drives(w,invalid,2)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed_kinematic_drives(w,NULL,1)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_memory_test_fail_after(0);
    const henka_result oom=henka_physics_world_step_fixed_kinematic_drives(w,commands,2);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(oom==HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed_kinematic_drives(w,commands,2)==HENKA_ERROR_LIMIT);
    for(unsigned i=0;i<3;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&after[i])==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&before[i],&after[i],sizeof(before[i]))==0);
    }
    for(unsigned i=0;i<2;++i)
    {
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,nodes[i],&new_pose)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&pose[i],&new_pose,sizeof(new_pose))==0);
    }
    HENKA_TEST_ASSERT(scene->render_revision==render_revision && scene->content_revision==content_revision);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,ids[2])==HENKA_SUCCESS);
    commands[0].linear_velocity=commands[1].linear_velocity=(henka_vec3){.3f,0,0};
    commands[0].angular_velocity=commands[1].angular_velocity=(henka_vec3){8,0,0};
    scene->render_revision=UINT64_MAX;scene->content_revision=UINT64_MAX;
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed_kinematic_drives(w,commands,2)!=HENKA_SUCCESS);
    for(unsigned i=0;i<2;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&after[i])==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&before[i],&after[i],sizeof(before[i]))==0);
    }
    scene->render_revision=render_revision;scene->content_revision=content_revision;
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed_kinematic_drives(w,commands,2)==HENKA_SUCCESS);
    for(unsigned i=0;i<2;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&after[i])==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(after[i].transform.position.x,before[i].transform.position.x+.005f,.000001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(after[i].angular_velocity.x,8,.000001f);
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,nodes[i],&new_pose)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&after[i].transform,&new_pose,sizeof(new_pose))==0);
    }
    HENKA_TEST_ASSERT(memcmp(&after[0].transform.rotation,&after[1].transform.rotation,sizeof(henka_quat))==0);
    henka_physics_world_destroy(w);henka_scene_destroy(scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
    puts("Atomic paired kinematic drive: invalid input, OOM, CCD refusal, scene refusal and exact success.");
}

/* The batch must preserve the same unrelated warm history as the
 * established setters, including when filtering previous pairs fails. */
static void henka_test_physics_drive_warm_equivalence(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_physics_world* worlds[2]={0};
    henka_physics_body_id ids[2][4]={0};
    for (unsigned w=0;w<2;++w)
    {
        HENKA_TEST_ASSERT(henka_physics_world_create(&worlds[w])==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(worlds[w],(henka_vec3){0,-10,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(worlds[w],.01f)==HENKA_SUCCESS);
        for (unsigned i=0;i<2;++i)
        {
            henka_physics_body_desc d=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
                henka_physics_collider_oriented_box((henka_vec3){.5f,.1f,.5f}),(henka_vec3){(float)i*3,0,0});
            d.material=(henka_physics_material){0,.8f,.6f,0,0};
            HENKA_TEST_ASSERT(henka_physics_body_create(worlds[w],&d,&ids[w][i*2])==HENKA_SUCCESS);
            d.type=HENKA_PHYSICS_BODY_DYNAMIC;d.collider=henka_physics_collider_oriented_box((henka_vec3){.5f,.5f,.5f});
            d.transform.position.y=.6f;
            HENKA_TEST_ASSERT(henka_physics_body_create(worlds[w],&d,&ids[w][i*2+1])==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(worlds[w])==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(worlds[w])==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_get_contact_solver_stats(worlds[w]).warm_started_rows>=2U);
    }
    const henka_physics_kinematic_drive drive={ids[0][0],{.02f,0,0},{0,0,0}};
    henka_physics_body_state before[4],after;
    for(unsigned i=0;i<4;++i)
        HENKA_TEST_ASSERT(henka_physics_body_get_state(worlds[0],ids[0][i],&before[i])==HENKA_SUCCESS);
    const henka_physics_contact_solver_stats previous=henka_physics_world_get_contact_solver_stats(worlds[0]);
    size_t n=0;
    const henka_physics_event* events=henka_physics_world_get_events(worlds[0],&n);
    henka_physics_event saved[4];
    HENKA_TEST_ASSERT(n<=4U);if(n)memcpy(saved,events,n*sizeof(*saved));
    unsigned failures=0;
    for(size_t fail=0;fail<3;++fail)
    {
        henka_memory_test_fail_after(fail);
        const henka_result r=henka_physics_world_step_fixed_kinematic_drives(worlds[0],&drive,1);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(r==HENKA_ERROR_OUT_OF_MEMORY);
        ++failures;
        for(unsigned i=0;i<4;++i)
        {
            HENKA_TEST_ASSERT(henka_physics_body_get_state(worlds[0],ids[0][i],&after)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(memcmp(&before[i],&after,sizeof(after))==0);
        }
        const henka_physics_contact_solver_stats stats=henka_physics_world_get_contact_solver_stats(worlds[0]);
        HENKA_TEST_ASSERT(stats.warm_started_rows==previous.warm_started_rows&&stats.contact_rows==previous.contact_rows);
        size_t after_count=0;events=henka_physics_world_get_events(worlds[0],&after_count);
        HENKA_TEST_ASSERT(after_count==n&&(!n||memcmp(saved,events,n*sizeof(*saved))==0));
    }
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed_kinematic_drives(worlds[0],&drive,1)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(worlds[1],ids[1][0],drive.linear_velocity)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(worlds[1],ids[1][0],drive.angular_velocity)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(worlds[1])==HENKA_SUCCESS);
    for(unsigned i=0;i<4;++i)
    {
        henka_physics_body_state other;
        HENKA_TEST_ASSERT(henka_physics_body_get_state(worlds[0],ids[0][i],&after)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(worlds[1],ids[1][i],&other)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&after,&other,sizeof(after))==0);
    }
    const henka_physics_contact_solver_stats a=henka_physics_world_get_contact_solver_stats(worlds[0]),
        b=henka_physics_world_get_contact_solver_stats(worlds[1]);
    HENKA_TEST_ASSERT(a.contact_rows==b.contact_rows&&a.warm_started_rows==b.warm_started_rows&&
        a.warm_started_rows>0U&&a.warm_started_rows<previous.warm_started_rows);
    printf("Kinematic warm pairs: prior=%zu batch=%zu legacy=%zu, exact rollback faults=%u\n",
        previous.warm_started_rows,a.warm_started_rows,b.warm_started_rows,failures);
    henka_physics_world_destroy(worlds[0]);henka_physics_world_destroy(worlds[1]);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

int main(void)
{
    henka_test_physics_angular_separating_impact();
    henka_test_physics_angular_unproven_separation();
    henka_test_physics_angular_recontact();
    henka_test_physics_kinematic_drive_batch();
    henka_test_physics_drive_warm_equivalence();
    if (g_henka_test_failures!=0) return 1;
    puts("Angular separating impact and rollback verified.");
    return 0;
}
