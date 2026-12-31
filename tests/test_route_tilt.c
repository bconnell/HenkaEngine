#include "../examples/sandbox3d/project_route_travel.h"
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"route tilt %d: %s\n",__LINE__,#x);return 1;}}while(0)
static henka_result field(sandbox3d_route_travel* d,const char* k,const char* v)
{
    bool handled=false;
    const henka_result r=sandbox3d_route_travel_field(d,k,v,&handled);
    return handled?r:HENKA_ERROR_UNKNOWN;
}
static bool close_vec(henka_vec3 a,henka_vec3 b,double tol)
{
    return henka_vec3_length(henka_vec3_subtract(a,b))<tol;
}
static henka_quat compose(float yaw,float pitch,float roll)
{
    return henka_quat_multiply(henka_quat_multiply(henka_quat_from_axis_angle((henka_vec3){0,1,0},yaw),
        henka_quat_from_axis_angle((henka_vec3){1,0,0},pitch)),henka_quat_from_axis_angle((henka_vec3){0,0,1},roll));
}
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    sandbox3d_route_travel d={0};
    CHECK(field(&d,"travel.rig.root","1")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.rig.offset","0.25,1,0.5")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.key.0","0,0.25,1,0.5,0,0,0,continuous")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.key.1","2,3.25,1.5,-2.5,0.17,-0.04,0.02,continuous")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.rig.heading.0","0")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.rig.heading.1","0.3")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.rig.tilt.1","0.15,-0.07")==HENKA_SUCCESS);
    henka_camera_path* path=NULL;
    CHECK(sandbox3d_route_travel_compile(&d,&path)==HENKA_ERROR_INVALID_ARGUMENT&&!path);
    CHECK(field(&d,"travel.rig.tilt.0","0,0")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.rig.tilt.0","0.1,0")==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(field(&d,"travel.rig.tilt.00","0,0")==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(field(&d,"Travel.rig.tilt.2","0,0")==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(field(&d,"travel.rig.tilt.2","nan,0")==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(sandbox3d_route_travel_compile(&d,&path)==HENKA_SUCCESS&&path);
    henka_camera_path_destroy(path);path=NULL;
    henka_scene* scene=NULL;CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity root=henka_scene_create_entity_named(scene,"vehicle"), child=henka_scene_create_entity_named(scene,"point");
    const henka_vec3 seat={.25f,1,.5f},local={.6f,.245f,2.485f},axis={0,0,1};
    henka_transform rest=henka_transform_identity();rest.position=local;
    CHECK(root&&child&&henka_scene_set_entity_transform(scene,child,rest)==HENKA_SUCCESS&&
        henka_scene_set_entity_parent(scene,child,root,HENKA_SCENE_PARENT_KEEP_LOCAL)==HENKA_SUCCESS&&
        henka_scene_set_entity_renderer_enabled(scene,child,true)==HENKA_SUCCESS&&
        henka_scene_set_entity_local_bounds(scene,child,(henka_bounds){{-.1f,-.1f,-.1f},{.1f,.1f,.1f}})==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(1,1,.1f,100);camera.position=seat;camera.yaw_radians=0;camera.pitch_radians=0;
    sandbox3d_route_visual_rig* rig=NULL;
    CHECK(sandbox3d_route_visual_rig_begin(&d,scene,root,&camera,&rig)==HENKA_SUCCESS&&rig);
    CHECK(sandbox3d_route_travel_compile_entry(&d,&camera,&path)==HENKA_SUCCESS);
    CHECK(henka_camera_path_sample(path,1.0,&camera)==HENKA_SUCCESS);
    const henka_quat expected=compose(.15f,.075f,-.035f);
    const henka_vec3 expected_root=henka_vec3_subtract(camera.position,henka_quat_rotate_vec3(expected,seat));
    const henka_vec3 expected_point=henka_vec3_add(expected_root,henka_quat_rotate_vec3(expected,local));
    sandbox3d_route_point_motion point={0},before={0},after={0};
    CHECK(sandbox3d_route_visual_rig_sample_point_motion(rig,local,axis,1,&point)==HENKA_SUCCESS);
    CHECK(close_vec(point.position,expected_point,1.e-5)&&close_vec(point.direction,henka_quat_rotate_vec3(expected,axis),1.e-5));
    CHECK(sandbox3d_route_visual_rig_sample_point_motion(rig,local,axis,.999,&before)==HENKA_SUCCESS&&
        sandbox3d_route_visual_rig_sample_point_motion(rig,local,axis,1.001,&after)==HENKA_SUCCESS);
    CHECK(fabs((after.position.x-before.position.x)/.002-point.point_velocity.x)<.0005&&
        fabs((after.position.y-before.position.y)/.002-point.point_velocity.y)<.0005&&
        fabs((after.position.z-before.position.z)/.002-point.point_velocity.z)<.0005);
    CHECK(sandbox3d_route_visual_rig_apply(rig,&camera,1)==HENKA_SUCCESS);
    henka_transform actual={0};CHECK(henka_scene_get_entity_transform(scene,child,&actual)==HENKA_SUCCESS&&close_vec(actual.position,expected_point,1.e-5));
    CHECK(sandbox3d_route_visual_rig_restore(rig)==HENKA_SUCCESS);
    sandbox3d_route_visual_rig_destroy(rig);rig=NULL;henka_camera_path_destroy(path);path=NULL;
    /* Nonzero initial attitude requires either its exact first key or an
     * explicitly admitted entry blend. Sample t=0 from the actual root. */
    henka_transform tilted=henka_transform_identity();tilted.rotation=compose(.2f,-.08f,.04f);
    CHECK(henka_scene_set_entity_transform(scene,root,tilted)==HENKA_SUCCESS);
    CHECK(henka_scene_get_entity_transform(scene,root,&tilted)==HENKA_SUCCESS);
    camera.position=henka_vec3_add(tilted.position,henka_quat_rotate_vec3(tilted.rotation,seat));
    camera.yaw_radians=0;camera.pitch_radians=0;camera.roll_radians=0;
    CHECK(sandbox3d_route_visual_rig_begin(&d,scene,root,&camera,&rig)==HENKA_ERROR_INVALID_STATE&&!rig);
    CHECK(field(&d,"travel.entry_seconds","0.5")==HENKA_SUCCESS);
    CHECK(sandbox3d_route_visual_rig_begin(&d,scene,root,&camera,&rig)==HENKA_SUCCESS&&rig);
    CHECK(sandbox3d_route_visual_rig_sample_point_motion(rig,local,axis,0,&point)==HENKA_SUCCESS&&
        close_vec(point.position,henka_vec3_add(tilted.position,henka_quat_rotate_vec3(tilted.rotation,local)),1.e-5)&&
        point.root_speed==0);
    CHECK(sandbox3d_route_visual_rig_apply(rig,&camera,0)==HENKA_SUCCESS);
    CHECK(sandbox3d_route_visual_rig_restore(rig)==HENKA_SUCCESS);
    CHECK(henka_scene_get_entity_transform(scene,root,&actual)==HENKA_SUCCESS&&
        close_vec(actual.position,tilted.position,1.e-5)&&
        close_vec(henka_quat_rotate_vec3(actual.rotation,axis),henka_quat_rotate_vec3(tilted.rotation,axis),1.e-5));
    sandbox3d_route_visual_rig_destroy(rig);
    henka_scene_destroy(scene);sandbox3d_route_travel_dispose(&d);
    CHECK(henka_memory_get_allocation_count()==baseline);
    puts("PASS native optional complete tilt track, exact camera-independent body orientation, analytic 3-axis point motion, restore and lifecycle");
    return 0;
}
