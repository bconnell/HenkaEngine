#include "../examples/sandbox3d/project_route_travel.h"
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"route adjustment %d: %s\n",__LINE__,#x);return 1;}}while(0)
static henka_result field(sandbox3d_route_travel* d,const char* k,const char* v)
{
    bool handled=false;henka_result r=sandbox3d_route_travel_field(d,k,v,&handled);return handled?r:HENKA_ERROR_UNKNOWN;
}
static bool close_vec(henka_vec3 a,henka_vec3 b,double tol){return henka_vec3_length(henka_vec3_subtract(a,b))<tol;}
static henka_quat rotation(float yaw,float pitch,float roll)
{
    return henka_quat_multiply(henka_quat_multiply(henka_quat_from_axis_angle((henka_vec3){0,1,0},yaw),
        henka_quat_from_axis_angle((henka_vec3){1,0,0},pitch)),henka_quat_from_axis_angle((henka_vec3){0,0,1},roll));
}
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    sandbox3d_route_travel d={0};
    CHECK(field(&d,"travel.rig.root","1")==HENKA_SUCCESS&&field(&d,"travel.rig.offset","0.25,1,0.5")==HENKA_SUCCESS&&
        field(&d,"travel.key.0","0,0.25,1,0.5,0,0,0,continuous")==HENKA_SUCCESS&&
        field(&d,"travel.key.1","2,3.25,1.5,-2.5,0.17,-0.04,0.02,continuous")==HENKA_SUCCESS&&
        field(&d,"travel.rig.heading.0","0")==HENKA_SUCCESS&&field(&d,"travel.rig.heading.1","0.3")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.rig.adjustment.1","1,0.02,0.06,-0.03")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.rig.adjustment.0","0,0,0,0")==HENKA_SUCCESS);
    henka_camera_path* path=NULL;CHECK(sandbox3d_route_travel_compile(&d,&path)==HENKA_ERROR_INVALID_ARGUMENT&&!path);
    CHECK(field(&d,"travel.rig.adjustment.2","2,0,0,0")==HENKA_SUCCESS);
    CHECK(field(&d,"travel.rig.adjustment.2","2,0,0,0")==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(field(&d,"travel.rig.adjustment.03","3,0,0,0")==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(sandbox3d_route_travel_compile(&d,&path)==HENKA_SUCCESS&&path);henka_camera_path_destroy(path);path=NULL;
    henka_scene* scene=NULL;CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity root=henka_scene_create_entity_named(scene,"vehicle"),child=henka_scene_create_entity_named(scene,"point");
    const henka_vec3 seat={.25f,1,.5f},local={.6f,.245f,2.485f},axis={0,0,1};
    henka_transform rest=henka_transform_identity();rest.position=local;
    CHECK(root&&child&&henka_scene_set_entity_transform(scene,child,rest)==HENKA_SUCCESS&&
        henka_scene_set_entity_parent(scene,child,root,HENKA_SCENE_PARENT_KEEP_LOCAL)==HENKA_SUCCESS&&
        henka_scene_set_entity_renderer_enabled(scene,child,true)==HENKA_SUCCESS&&
        henka_scene_set_entity_local_bounds(scene,child,(henka_bounds){{-.1f,-.1f,-.1f},{.1f,.1f,.1f}})==HENKA_SUCCESS);
    henka_camera initial=henka_camera_create_perspective(1,1,.1f,100);initial.position=seat;initial.yaw_radians=0;initial.pitch_radians=0;
    CHECK(henka_scene_set_camera(scene,&initial)==HENKA_SUCCESS);
    sandbox3d_route_visual_rig* rig=NULL;CHECK(sandbox3d_route_visual_rig_begin(&d,scene,root,&initial,&rig)==HENKA_SUCCESS&&rig);
    CHECK(sandbox3d_route_visual_rig_has_adjustment(rig));
    CHECK(sandbox3d_route_travel_compile_entry(&d,&initial,&path)==HENKA_SUCCESS);
    henka_camera_path_player* player=NULL;
    CHECK(henka_camera_path_player_begin_filtered(path,scene,sandbox3d_route_visual_rig_filter_camera,rig,&player)==HENKA_SUCCESS);
    henka_camera next={0},base=initial;double elapsed=0;
    CHECK(henka_camera_path_sample(path,1,&base)==HENKA_SUCCESS);
    CHECK(henka_camera_path_player_prepare_advance(player,1,&next,&elapsed)==HENKA_SUCCESS&&elapsed==1);
    const henka_quat yaw=rotation(.15f,0,0),tilted=rotation(.15f,.06f,-.03f);
    henka_vec3 expected_root=henka_vec3_subtract(base.position,henka_quat_rotate_vec3(yaw,seat));expected_root.y+=.02f;
    const henka_vec3 expected_point=henka_vec3_add(expected_root,henka_quat_rotate_vec3(tilted,local));
    const henka_vec3 expected_camera=henka_vec3_add(expected_root,henka_quat_rotate_vec3(tilted,seat));
    CHECK(close_vec(next.position,expected_camera,1.e-5)&&!close_vec(next.position,base.position,.001));
    sandbox3d_route_point_motion motion={0},before={0},after={0};
    CHECK(sandbox3d_route_visual_rig_sample_point_motion(rig,local,axis,1,&motion)==HENKA_SUCCESS&&close_vec(motion.position,expected_point,1.e-5));
    CHECK(sandbox3d_route_visual_rig_sample_point_motion(rig,local,axis,.999,&before)==HENKA_SUCCESS&&
        sandbox3d_route_visual_rig_sample_point_motion(rig,local,axis,1.001,&after)==HENKA_SUCCESS);
    CHECK(fabs((after.position.x-before.position.x)/.002-motion.point_velocity.x)<.001&&
        fabs((after.position.y-before.position.y)/.002-motion.point_velocity.y)<.001&&
        fabs((after.position.z-before.position.z)/.002-motion.point_velocity.z)<.001);
    /* Horizontal root motion is the exact original authored native path;
     * independent body attitude samples cannot refit its tangents. */
    const henka_camera_path_key heading_keys[]={{0,seat,0,0,0,HENKA_CAMERA_PATH_CONTINUOUS},
        {2,{3.25f,1.5f,-2.5f},.3f,0,0,HENKA_CAMERA_PATH_CONTINUOUS}};
    henka_camera_path* heading=NULL;CHECK(henka_camera_path_create(heading_keys,2,&heading)==HENKA_SUCCESS);
    sandbox3d_route_point_motion unadjusted={0};
    CHECK(sandbox3d_route_path_point_motion(heading,henka_transform_identity(),seat,local,axis,1,&unadjusted)==HENKA_SUCCESS);
    CHECK(motion.root_velocity.x==unadjusted.root_velocity.x&&motion.root_velocity.z==unadjusted.root_velocity.z);
    CHECK(sandbox3d_route_visual_rig_apply(rig,&next,elapsed)==HENKA_SUCCESS&&henka_camera_path_player_commit_advance(player)==HENKA_SUCCESS);
    henka_transform actual={0};CHECK(henka_scene_get_entity_transform(scene,child,&actual)==HENKA_SUCCESS&&close_vec(actual.position,expected_point,1.e-5));
    CHECK(sandbox3d_route_visual_rig_restore(rig)==HENKA_SUCCESS&&henka_camera_path_player_cancel(player)==HENKA_SUCCESS&&henka_camera_path_player_destroy(player)==HENKA_SUCCESS);
    sandbox3d_route_visual_rig_destroy(rig);henka_camera_path_destroy(path);henka_camera_path_destroy(heading);
    henka_scene_destroy(scene);sandbox3d_route_travel_dispose(&d);CHECK(henka_memory_get_allocation_count()==baseline);
    puts("PASS independent body adjustment, native prepared camera/rig pose, exact base horizontal motion, 3-axis point derivative, restoration");return 0;
}
