#include <henka/core.h>
#include <henka/memory.h>
#include <henka/physics.h>
#include <henka/scene.h>
#include "../engine/src/core/memory_internal.h"

#include <float.h>
#include <math.h>
#include <stdio.h>

static unsigned failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "point impulse:%d: %s\n", __LINE__, #condition); ++failures; \
} } while (0)
#define REQUIRE(condition) do { if (!(condition)) { \
    fprintf(stderr, "point impulse setup:%d: %s\n", __LINE__, #condition); return false; \
} } while (0)

static bool close_value(float a, float b)
{
    return fabsf(a - b) <= 1.0e-5f * fmaxf(1.0f, fabsf(b));
}
static bool close_vec(henka_vec3 a, henka_vec3 b)
{
    return close_value(a.x,b.x) && close_value(a.y,b.y) && close_value(a.z,b.z);
}
static henka_physics_body_desc body_desc(henka_physics_body_type type, henka_physics_collider_desc collider)
{
    henka_physics_body_desc d = {0};
    d.type=type;
    d.transform=henka_transform_identity();
    d.mass=2.0f;
    d.material=(henka_physics_material){0};
    d.collider=collider;
    return d;
}

static bool test_sphere_torque(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id id=0;
    henka_physics_body_state s;
    REQUIRE(henka_physics_world_create(&w)==HENKA_SUCCESS);
    REQUIRE(henka_physics_world_set_gravity(w,(henka_vec3){0})==HENKA_SUCCESS);
    REQUIRE(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
    henka_physics_body_desc d=body_desc(HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(0.5f));
    REQUIRE(henka_physics_body_create(w,&d,&id)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_apply_torque(w,id,(henka_vec3){0,0,1})==HENKA_SUCCESS);
    REQUIRE(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,id,&s)==HENKA_SUCCESS);
    /* Solid sphere: I=2mr²/5=.2 kg m²; delta omega=T dt / I=.5 rad/s. */
    printf("Sphere torque observed angular z %.9g, analytic 0.5\n",(double)s.angular_velocity.z);
    CHECK(close_vec(s.angular_velocity,(henka_vec3){0,0,0.5f}));
    CHECK(close_vec(s.linear_velocity,(henka_vec3){0}));
    REQUIRE(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,id,&s)==HENKA_SUCCESS);
    CHECK(close_value(s.angular_velocity.z,0.5f)); /* impulse/torque is not replayed */
    henka_physics_world_destroy(w);
    return true;
}
#ifndef HENKA_POINT_IMPULSE_BASELINE
static bool test_point_impulse(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id sphere=0,other=0,stationary=0,box=0;
    henka_physics_body_state before,after,unrelated;
    REQUIRE(henka_physics_world_create(&w)==HENKA_SUCCESS);
    REQUIRE(henka_physics_world_set_gravity(w,(henka_vec3){0})==HENKA_SUCCESS);
    henka_physics_body_desc d=body_desc(HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(0.5f));
    d.transform.position=(henka_vec3){3,4,5};
    d.collider.offset=(henka_vec3){0.25f,0,0};
    REQUIRE(henka_physics_body_create(w,&d,&sphere)==HENKA_SUCCESS);
    d.transform.position=(henka_vec3){-3,-4,-5};
    d.collider.offset=(henka_vec3){0};
    REQUIRE(henka_physics_body_create(w,&d,&other)==HENKA_SUCCESS);
    d.type=HENKA_PHYSICS_BODY_STATIC;
    REQUIRE(henka_physics_body_create(w,&d,&stationary)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,other,&unrelated)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,sphere,&before)==HENKA_SUCCESS);
    /* The world application point is relative to the existing world-space
       collider center, not the entity origin. J=(2,0,0), lever=(0,.25,0),
       angular impulse=(0,0,-.5), I=.2 => omega_z=-2.5. */
    REQUIRE(henka_physics_body_apply_impulse_at_point(w,sphere,(henka_vec3){2,0,0},(henka_vec3){3.25f,4.25f,5})==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,sphere,&after)==HENKA_SUCCESS);
    CHECK(close_vec(after.linear_velocity,(henka_vec3){1,0,0}));
    CHECK(close_vec(after.angular_velocity,(henka_vec3){0,0,-2.5f}));
    CHECK(close_vec(after.transform.position,before.transform.position));
    REQUIRE(henka_physics_body_apply_impulse_at_point(w,sphere,(henka_vec3){0,2,0},(henka_vec3){3.25f,4,5})==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,sphere,&before)==HENKA_SUCCESS);
    CHECK(close_vec(before.linear_velocity,(henka_vec3){1,1,0}));
    CHECK(close_vec(before.angular_velocity,(henka_vec3){0,0,-2.5f}));
    CHECK(henka_physics_body_apply_impulse_at_point(w,sphere,(henka_vec3){FLT_MAX,0,0},(henka_vec3){0,FLT_MAX,0})!=HENKA_SUCCESS);
    CHECK(henka_physics_body_apply_impulse_at_point(w,sphere,(henka_vec3){NAN,0,0},(henka_vec3){0})!=HENKA_SUCCESS);
    CHECK(henka_physics_body_apply_impulse_at_point(w,sphere,(henka_vec3){1,0,0},(henka_vec3){0,INFINITY,0})!=HENKA_SUCCESS);
    CHECK(henka_physics_body_apply_impulse_at_point(w,stationary,(henka_vec3){1,0,0},(henka_vec3){0})!=HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,sphere,&after)==HENKA_SUCCESS);
    CHECK(close_vec(after.linear_velocity,before.linear_velocity));
    CHECK(close_vec(after.angular_velocity,before.angular_velocity));
    CHECK(close_vec(after.transform.position,before.transform.position));
    REQUIRE(henka_physics_body_get_state(w,other,&after)==HENKA_SUCCESS);
    CHECK(close_vec(after.linear_velocity,unrelated.linear_velocity));
    CHECK(close_vec(after.angular_velocity,unrelated.angular_velocity));
    CHECK(close_vec(after.transform.position,unrelated.transform.position));

    d=body_desc(HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_box((henka_vec3){1,2,3}));
    REQUIRE(henka_physics_body_create(w,&d,&box)==HENKA_SUCCESS);
    /* Legacy AABB has no physically rotating shape: do not silently claim spin. */
    CHECK(henka_physics_body_apply_impulse_at_point(w,box,(henka_vec3){2,0,0},(henka_vec3){0,1,0})!=HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,box,&after)==HENKA_SUCCESS);
    CHECK(close_vec(after.linear_velocity,(henka_vec3){0}));
    CHECK(close_vec(after.angular_velocity,(henka_vec3){0}));
    d.collider=henka_physics_collider_oriented_box((henka_vec3){1,2,3});
    REQUIRE(henka_physics_body_create(w,&d,&box)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_apply_impulse_at_point(w,box,(henka_vec3){2,0,0},(henka_vec3){0,1,0})==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,box,&after)==HENKA_SUCCESS);
    /* Box Iz=m(hx²+hy²)/3=10/3. angular impulse=-2. */
    CHECK(close_vec(after.angular_velocity,(henka_vec3){0,0,-0.6f}));
    CHECK(close_vec(after.linear_velocity,(henka_vec3){1,0,0}));
    d.transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},1.57079632679f);
    REQUIRE(henka_physics_body_create(w,&d,&box)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_apply_impulse_at_point(w,box,(henka_vec3){2,0,0},(henka_vec3){0,1,0})==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,box,&after)==HENKA_SUCCESS);
    /* Rotating 90 degrees about Y maps the local X moment to world Z. */
    CHECK(close_vec(after.angular_velocity,(henka_vec3){0,0,-3.0f/13.0f}));
    CHECK(close_vec(after.linear_velocity,(henka_vec3){1,0,0}));

    henka_physics_compound_part parts[2]={0};
    for (size_t i=0;i<2U;++i)
    {
        parts[i].shape=HENKA_PHYSICS_SHAPE_SPHERE;
        parts[i].rotation=henka_quat_identity();
        parts[i].radius=0.5f;
        parts[i].position.x=i?2.0f:-2.0f;
    }
    henka_physics_collider_desc compound;
    REQUIRE(henka_physics_collider_compound(parts,2,&compound)==HENKA_SUCCESS);
    d=body_desc(HENKA_PHYSICS_BODY_DYNAMIC,compound);
    REQUIRE(henka_physics_body_create(w,&d,&box)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_apply_impulse_at_point(w,box,(henka_vec3){2,0,0},(henka_vec3){0,1,0})==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,box,&after)==HENKA_SUCCESS);
    /* Two unit-mass sphere children: Izz=2*(.1+4)=8.2. */
    CHECK(close_vec(after.angular_velocity,(henka_vec3){0,0,-2.0f/8.2f}));
    CHECK(close_vec(after.linear_velocity,(henka_vec3){1,0,0}));

    d=body_desc(HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(0.5f));
    d.transform.scale=(henka_vec3){2,2,2};
    REQUIRE(henka_physics_body_create(w,&d,&box)==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_apply_impulse_at_point(w,box,(henka_vec3){2,0,0},(henka_vec3){0,1,0})==HENKA_SUCCESS);
    REQUIRE(henka_physics_body_get_state(w,box,&after)==HENKA_SUCCESS);
    CHECK(close_vec(after.angular_velocity,(henka_vec3){0,0,-2.5f}));
    CHECK(close_vec(after.linear_velocity,(henka_vec3){1,0,0}));
    henka_physics_world_destroy(w);
    return true;
}
#endif
static bool test_selected_body_reset(void)
{
    henka_physics_world* w=NULL;henka_scene* scene=NULL;
    henka_physics_body_id ids[3]={0};henka_entity entities[3];
    REQUIRE(henka_physics_world_create(&w)==HENKA_SUCCESS&&henka_scene_create(&scene)==HENKA_SUCCESS);
    for(unsigned i=0;i<3;++i)
    {
        entities[i]=henka_scene_create_entity(scene);REQUIRE(entities[i]!=HENKA_INVALID_ENTITY);
        henka_physics_body_desc d=body_desc(HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(.2f));
        d.transform.position.x=(float)i*3;d.linked_scene=scene;d.linked_entity=entities[i];
        REQUIRE(henka_physics_body_create(w,&d,&ids[i])==HENKA_SUCCESS);
        d.transform.position.y=2;
        REQUIRE(henka_physics_body_set_transform(w,ids[i],d.transform,false)==HENKA_SUCCESS);
        REQUIRE(henka_physics_body_set_linear_velocity(w,ids[i],(henka_vec3){1,2,3})==HENKA_SUCCESS);
        REQUIRE(henka_physics_body_set_angular_velocity(w,ids[i],(henka_vec3){3,2,1})==HENKA_SUCCESS);
    }
    const henka_physics_body_id duplicate[]={ids[0],ids[0]},missing[]={ids[0],UINT32_MAX};
    CHECK(henka_physics_world_reset_selected(w,duplicate,2)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_physics_world_reset_selected(w,missing,2)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_memory_test_fail_after(0);
    const henka_result failed=henka_physics_world_reset_selected(w,ids,2);
    henka_memory_test_disable_failures();
    CHECK(failed==HENKA_ERROR_OUT_OF_MEMORY);
    for(unsigned i=0;i<3;i++){
        henka_physics_body_state s;henka_transform t;
        REQUIRE(henka_physics_body_get_state(w,ids[i],&s)==HENKA_SUCCESS);
        REQUIRE(henka_scene_get_entity_transform(scene,entities[i],&t)==HENKA_SUCCESS);
        CHECK(s.transform.position.y==2&&t.position.y==2&&s.linear_velocity.x==1&&s.angular_velocity.x==3);
    }
    REQUIRE(henka_physics_world_reset_selected(w,ids,2)==HENKA_SUCCESS);
    for(unsigned i=0;i<3;++i){
        henka_physics_body_state s;henka_transform t;
        REQUIRE(henka_physics_body_get_state(w,ids[i],&s)==HENKA_SUCCESS);
        REQUIRE(henka_scene_get_entity_transform(scene,entities[i],&t)==HENKA_SUCCESS);
        CHECK(s.transform.position.y==(i<2?0:2)&&t.position.y==s.transform.position.y);
        CHECK(s.linear_velocity.x==(i<2?0:1)&&s.angular_velocity.x==(i<2?0:3));
    }
    henka_physics_world_destroy(w);henka_scene_destroy(scene);return true;
}

int main(void)
{
    CHECK(test_selected_body_reset());
    CHECK(test_sphere_torque());
#ifndef HENKA_POINT_IMPULSE_BASELINE
    CHECK(test_point_impulse());
#endif
    CHECK(henka_memory_get_allocation_count()==0);
    if (failures) return 1;
    puts("Point impulse and analytic sphere torque: PASS");
    return 0;
}
