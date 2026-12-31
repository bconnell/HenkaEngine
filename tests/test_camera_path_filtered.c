#include <henka/camera_path.h>
#include <henka/memory.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"filtered camera path %d: %s\n",__LINE__,#x);return 1;}}while(0)
typedef struct filter_context { unsigned calls; bool reject; bool invalid; } filter_context;
static henka_result filter_pose(const void* context,double elapsed,const henka_camera* base,henka_camera_path_pose* out)
{
    /* Test instrumentation counts calls; actual presentation providers
     * must return deterministic pose samples without scene mutation. */
    filter_context* f=(filter_context*)context;++f->calls;
    if(f->reject)return HENKA_ERROR_INVALID_STATE;
    *out=(henka_camera_path_pose){base->position,base->yaw_radians,base->pitch_radians,base->roll_radians};
    out->position.y+=(float)elapsed*.25f;
    out->roll_radians+=(float)elapsed*.1f;
    if(f->invalid)out->position.y=NAN;
    return HENKA_SUCCESS;
}
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene* scene=NULL;CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    henka_camera original=henka_camera_create_perspective(1,1,.1f,100);
    original.position=(henka_vec3){0,1,0};original.yaw_radians=0;original.pitch_radians=0;
    CHECK(henka_scene_set_camera(scene,&original)==HENKA_SUCCESS);
    const henka_camera_path_key keys[]={{0,{0,1,0},0,0,0,HENKA_CAMERA_PATH_LINEAR},{4,{4,1,0},0,0,0,HENKA_CAMERA_PATH_LINEAR}};
    henka_camera_path* path=NULL;CHECK(henka_camera_path_create(keys,2,&path)==HENKA_SUCCESS);
    filter_context f={0};henka_camera_path_player* player=NULL;
    CHECK(henka_camera_path_player_begin_filtered(path,scene,filter_pose,&f,&player)==HENKA_SUCCESS&&f.calls==1);
    henka_camera planned={0},current={0};double next=-1,elapsed=-1,duration=-1;
    henka_camera_path_player_state state;
    CHECK(henka_camera_path_player_prepare_advance(player,1,&planned,&next)==HENKA_SUCCESS&&next==1&&f.calls==2);
    CHECK(planned.position.x==1&&planned.position.y==1.25f&&fabsf(planned.roll_radians-.1f)<1.e-6f);
    CHECK(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS&&elapsed==0&&duration==4);
    CHECK(henka_scene_get_camera(scene,&current)==HENKA_SUCCESS&&current.position.x==0&&current.position.y==1);
    CHECK(henka_camera_path_player_prepare_advance(player,1,&planned,&next)==HENKA_ERROR_INVALID_STATE&&f.calls==2);
    henka_camera_set_aspect_ratio(&current,1.5f);CHECK(henka_scene_set_camera(scene,&current)==HENKA_SUCCESS);
    CHECK(henka_camera_path_player_commit_advance(player)==HENKA_SUCCESS&&f.calls==2);
    CHECK(henka_scene_get_camera(scene,&current)==HENKA_SUCCESS&&current.position.x==1&&current.position.y==1.25f&&current.aspect_ratio==1.5f);
    CHECK(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS&&elapsed==1);
    f.reject=true;const henka_camera before=planned;const double old_next=next;
    CHECK(henka_camera_path_player_prepare_advance(player,1,&planned,&next)==HENKA_ERROR_INVALID_STATE&&
        !memcmp(&planned,&before,sizeof planned)&&next==old_next&&f.calls==3);
    CHECK(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS&&elapsed==1);
    f.reject=false;f.invalid=true;
    CHECK(henka_camera_path_player_prepare_advance(player,1,&planned,&next)==HENKA_ERROR_INVALID_ARGUMENT&&
        !memcmp(&planned,&before,sizeof planned)&&next==old_next&&f.calls==4);
    f.invalid=false;
    CHECK(henka_camera_path_player_prepare_advance(player,1,&planned,&next)==HENKA_SUCCESS&&f.calls==5);
    current.position.z=7;CHECK(henka_scene_set_camera(scene,&current)==HENKA_SUCCESS);
    CHECK(henka_camera_path_player_commit_advance(player)==HENKA_ERROR_INVALID_STATE&&f.calls==5);
    CHECK(henka_scene_get_camera(scene,&current)==HENKA_SUCCESS&&current.position.z==7);
    CHECK(henka_camera_path_player_discard_advance(player)==HENKA_SUCCESS);
    current.position.z=0;CHECK(henka_scene_set_camera(scene,&current)==HENKA_SUCCESS);
    CHECK(henka_camera_path_player_advance(player,1)==HENKA_SUCCESS&&f.calls==6);
    CHECK(henka_scene_get_camera(scene,&current)==HENKA_SUCCESS&&current.position.x==2&&current.position.y==1.5f);
    CHECK(henka_camera_path_player_cancel(player)==HENKA_SUCCESS&&henka_camera_path_player_destroy(player)==HENKA_SUCCESS);
    CHECK(henka_scene_get_camera(scene,&current)==HENKA_SUCCESS&&current.position.x==0&&current.position.y==1&&current.aspect_ratio==1.5f);
    henka_camera_path_destroy(path);henka_scene_destroy(scene);
    CHECK(henka_memory_get_allocation_count()==baseline);
    puts("PASS filtered native camera pose prepared once, scene/time unchanged until commit, live lens preserved, invalid/external ownership rejection and exact cancellation");
    return 0;
}
