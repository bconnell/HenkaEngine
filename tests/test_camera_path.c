#include <henka/camera_path.h>
#include <henka/core.h>
#include <henka/memory.h>
#include <math.h>
#include <float.h>
#include <stdio.h>
#include <string.h>
#include "../engine/src/core/memory_internal.h"

#define VERIFY(v) do {if (!(v)) {fprintf(stderr,"camera path regression %d: %s\n",__LINE__,#v);goto cleanup;}} while(0)
#define CLOSE(a,b) (fabs((double)(a)-(double)(b))<0.0001)

int main(void)
{
    const size_t baseline = henka_memory_get_allocation_count();
    henka_scene* scene = NULL;
    henka_camera_path* path = NULL;
    henka_camera_path* single = NULL;
    henka_camera_path* extreme = NULL;
    henka_camera_path* wrapped = NULL;
    henka_camera_path_player* player = NULL;
    henka_camera_path_player_state state;
    double elapsed=0,duration=0;
    bool ok = false;
    henka_camera_path_key keys[] = {
        {0,{0,1,4},179*HENKA_DEG_TO_RAD,0,179*HENKA_DEG_TO_RAD,HENKA_CAMERA_PATH_LINEAR},
        {2,{2,1,4},-179*HENKA_DEG_TO_RAD,0,-179*HENKA_DEG_TO_RAD,HENKA_CAMERA_PATH_EASE_IN_OUT},
        {6,{2,1,0},-90*HENKA_DEG_TO_RAD,0,0,HENKA_CAMERA_PATH_LINEAR},
        {7,{2,1,0},-90*HENKA_DEG_TO_RAD,0,0,HENKA_CAMERA_PATH_LINEAR}};
    henka_camera c = henka_camera_create_orthographic(8.0f,1.5f,.25f,80.0f);
    henka_camera_path_key original[4];
    memcpy(original,keys,sizeof(keys));
    VERIFY(henka_camera_path_create(keys,4,&path)==HENKA_SUCCESS);
    VERIFY(memcmp(keys,original,sizeof(keys))==0);
    const size_t path_allocations=henka_memory_get_allocation_count();
    for(size_t i=0;i<2;++i)
    {
        henka_camera_path* preserved=path;
        henka_memory_test_fail_after(i);
        const henka_result r=henka_camera_path_create(keys,4,&path);
        henka_memory_test_disable_failures();
        VERIFY(r==HENKA_ERROR_OUT_OF_MEMORY&&path==preserved);
        VERIFY(henka_memory_get_allocation_count()==path_allocations);
    }
    keys[1].position.x=99; /* copied, not borrowed */
    VERIFY(henka_camera_path_create(keys,0,&path)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(henka_camera_path_sample(path,1,&c)==HENKA_SUCCESS);
    VERIFY(CLOSE(c.position.x,1)&&CLOSE(c.position.y,1)&&CLOSE(c.position.z,4));
    VERIFY(CLOSE(fabs(c.yaw_radians),HENKA_PI)&&CLOSE(fabs(c.roll_radians),HENKA_PI));
    VERIFY(c.projection_mode==HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC&&c.orthographic_height==8&&c.aspect_ratio==1.5f);
    henka_camera checkpoint=c;
    VERIFY(henka_camera_path_sample(path,NAN,&c)==HENKA_ERROR_INVALID_ARGUMENT&&henka_camera_equal(&c,&checkpoint));
    VERIFY(henka_camera_path_sample(NULL,1,&c)==HENKA_ERROR_INVALID_ARGUMENT&&henka_camera_equal(&c,&checkpoint));
    VERIFY(henka_camera_path_sample(path,-4,&c)==HENKA_SUCCESS&&c.position.x==0);
    VERIFY(henka_camera_path_sample(path,2,&c)==HENKA_SUCCESS&&c.position.x==2&&c.position.z==4);
    const henka_vec3 f=henka_camera_get_forward(&c);
    VERIFY(henka_camera_path_sample(path,2-1e-7,&c)==HENKA_SUCCESS);
    const henka_vec3 g=henka_camera_get_forward(&c);
    VERIFY(CLOSE(f.x,g.x)&&CLOSE(f.y,g.y)&&CLOSE(f.z,g.z));
    VERIFY(henka_camera_path_sample(path,3,&c)==HENKA_SUCCESS&&CLOSE(c.position.z,3.375));
    VERIFY(henka_camera_path_sample(path,4,&c)==HENKA_SUCCESS&&CLOSE(c.position.z,2));
    VERIFY(henka_camera_path_sample(path,99,&c)==HENKA_SUCCESS&&c.position.z==0);
    VERIFY(henka_camera_path_sample(path,6.5,&c)==HENKA_SUCCESS&&c.position.z==0);
    VERIFY(henka_camera_path_create(keys,1,&single)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_sample(single,100,&c)==HENKA_SUCCESS&&c.position.x==0);
    /* Exact authored path derivatives: no finite differences, no sampling
       of a previous render frame, shortest-arc angular velocity. */
    henka_camera_path_motion motion={0};
    VERIFY(henka_camera_path_sample_motion(path,1,&motion)==HENKA_SUCCESS &&
        CLOSE(motion.x,1)&&CLOSE(motion.y,0)&&CLOSE(motion.z,0)&&CLOSE(motion.yaw_radians_per_second,HENKA_DEG_TO_RAD));
    VERIFY(henka_camera_path_sample_motion(path,2,&motion)==HENKA_SUCCESS &&
        motion.x==0&&motion.z==0&&motion.yaw_radians_per_second==0);
    VERIFY(henka_camera_path_sample_motion(path,4,&motion)==HENKA_SUCCESS &&
        CLOSE(motion.x,0)&&CLOSE(motion.z,-1.5)&&CLOSE(motion.yaw_radians_per_second,89*HENKA_DEG_TO_RAD*0.375));
    VERIFY(henka_camera_path_sample_motion(path,7,&motion)==HENKA_SUCCESS &&
        motion.x==0&&motion.y==0&&motion.z==0&&motion.yaw_radians_per_second==0);
    VERIFY(henka_camera_path_sample_motion(single,1e100,&motion)==HENKA_SUCCESS &&
        motion.x==0&&motion.z==0);
    motion.x=123;
    VERIFY(henka_camera_path_sample_motion(path,NAN,&motion)==HENKA_ERROR_INVALID_ARGUMENT&&motion.x==123);
    const henka_camera_path_key extreme_keys[]={{0,{0,0,0},0,0,0,HENKA_CAMERA_PATH_LINEAR},
        {DBL_MIN/100.0,{1000.0f,0,0},0,0,0,HENKA_CAMERA_PATH_LINEAR}};
    VERIFY(henka_camera_path_create(extreme_keys,2U,&extreme)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_sample_motion(extreme,DBL_MIN/200.0,&motion)==HENKA_ERROR_NUMERIC_RANGE&&motion.x==123);
    /* Equivalent orientations must not introduce a turn or angular velocity,
     * even if a key contains many accumulated revolutions. */
    const float principal = atan2f(sinf(FLT_MAX), cosf(FLT_MAX));
    const henka_camera_path_key revolutions[] = {
        {0, {0,0,0}, FLT_MAX, 0, -principal, HENKA_CAMERA_PATH_LINEAR},
        {1, {0,0,0}, principal, 0, -FLT_MAX, HENKA_CAMERA_PATH_LINEAR}};
    henka_camera probe = c;
    VERIFY(henka_camera_path_create(revolutions, 2, &wrapped) == HENKA_SUCCESS);
    VERIFY(henka_camera_path_sample(wrapped, 0.5, &probe) == HENKA_SUCCESS);
    VERIFY(CLOSE(probe.yaw_radians, principal) && CLOSE(probe.roll_radians, -principal));
    VERIFY(henka_camera_path_sample_motion(wrapped, 0.5, &motion) == HENKA_SUCCESS);
    VERIFY(CLOSE(motion.yaw_radians_per_second, 0) && CLOSE(motion.roll_radians_per_second, 0));
    VERIFY(henka_camera_path_sample(wrapped, 1, &probe) == HENKA_SUCCESS);
    VERIFY(probe.roll_radians == -FLT_MAX);

    keys[1].seconds=0;
    VERIFY(henka_camera_path_create(keys,4,&path)==HENKA_ERROR_INVALID_ARGUMENT);
    keys[1].seconds=2; keys[2].pitch_radians=4;
    VERIFY(henka_camera_path_create(keys,4,&path)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(henka_scene_create(&scene)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_apply(path,0,scene)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(henka_scene_set_camera(scene,&c)==HENKA_SUCCESS);
    const size_t allocation_before=henka_memory_get_allocation_count();
    for (int i=0;i<=600;++i)
        VERIFY(henka_camera_path_apply(path,(double)i/100.0,scene)==HENKA_SUCCESS);
    VERIFY(henka_memory_get_allocation_count()==allocation_before);
    VERIFY(henka_scene_get_camera(scene,&c)==HENKA_SUCCESS);
    VERIFY(c.position.x==2&&c.position.z==0&&c.projection_mode==HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC);
    checkpoint=c;
    const uint64_t revision=henka_scene_get_render_revision(scene);
    VERIFY(henka_camera_path_apply(path,6,scene)==HENKA_SUCCESS&&henka_scene_get_render_revision(scene)==revision);
    VERIFY(henka_camera_path_apply(path,INFINITY,scene)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(henka_scene_get_camera(scene,&c)==HENKA_SUCCESS&&henka_camera_equal(&c,&checkpoint));
    VERIFY(henka_scene_get_render_revision(scene)==revision);
    henka_memory_test_fail_after(0);
    const henka_result fail_begin=henka_camera_path_player_begin(path,scene,&player);
    henka_memory_test_disable_failures();
    VERIFY(fail_begin==HENKA_ERROR_OUT_OF_MEMORY&&player==NULL);
    VERIFY(henka_scene_get_camera(scene,&c)==HENKA_SUCCESS&&henka_camera_equal(&c,&checkpoint));
    VERIFY(henka_camera_path_player_begin(path,scene,&player)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS);
    VERIFY(state==HENKA_CAMERA_PATH_PLAYING&&elapsed==0&&duration==7);
    VERIFY(henka_camera_path_player_destroy(player)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_camera_path_player_commit(player)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_camera_path_player_advance(player,1)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_pause(player,true)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_advance(player,4)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS&&state==HENKA_CAMERA_PATH_PAUSED&&elapsed==1);
    VERIFY(henka_camera_path_player_pause(player,false)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_advance(player,-1)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(henka_scene_get_camera(scene,&c)==HENKA_SUCCESS);
    c.aspect_ratio=2;
    VERIFY(henka_scene_set_camera(scene,&c)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_advance(player,1)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_validate_pose(player)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_cancel(player)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_camera(scene,&c)==HENKA_SUCCESS);
    checkpoint.aspect_ratio=2;
    VERIFY(henka_camera_equal(&c,&checkpoint));
    VERIFY(henka_camera_path_player_destroy(player)==HENKA_SUCCESS);player=NULL;
    VERIFY(henka_camera_path_player_begin(path,scene,&player)==HENKA_SUCCESS);
    /* Common fixed update rates must finish on the same authored frame.
     * Discarded previews and zero deltas cannot consume a time remainder. */
    for (int hz=30;hz<=120;hz*=2)
    {
        const double step=1.0/(double)hz;
        for (int frame=0;frame<7*hz;++frame)
        {
            henka_camera preview;
            double proposed;
            VERIFY(henka_camera_path_player_prepare_advance(player,step,&preview,&proposed)==HENKA_SUCCESS);
            VERIFY(henka_camera_path_player_discard_advance(player)==HENKA_SUCCESS);
            VERIFY(henka_camera_path_player_advance(player,0.0)==HENKA_SUCCESS);
            VERIFY(henka_camera_path_player_advance(player,step)==HENKA_SUCCESS);
            VERIFY(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS);
            VERIFY(elapsed==proposed);
            VERIFY(state==(frame+1==7*hz?HENKA_CAMERA_PATH_COMPLETED:HENKA_CAMERA_PATH_PLAYING));
        }
        VERIFY(elapsed==7.0);
        VERIFY(henka_camera_path_player_cancel(player)==HENKA_SUCCESS);
        VERIFY(henka_camera_path_player_destroy(player)==HENKA_SUCCESS);player=NULL;
        VERIFY(henka_camera_path_player_begin(path,scene,&player)==HENKA_SUCCESS);
    }
    VERIFY(henka_camera_path_player_advance(player,100)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS);
    VERIFY(state==HENKA_CAMERA_PATH_COMPLETED&&elapsed==duration&&duration==7);
    VERIFY(henka_camera_path_player_advance(player,0)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_camera_path_player_commit(player)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_destroy(player)==HENKA_SUCCESS);player=NULL;
    VERIFY(henka_camera_path_player_begin(path,scene,&player)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_camera(scene,&c)==HENKA_SUCCESS);
    c.position.x=27;
    VERIFY(henka_scene_set_camera(scene,&c)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_advance(player,1)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_camera_path_player_validate_pose(player)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_camera_path_player_cancel(player)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS&&elapsed==0);
    VERIFY(henka_scene_get_camera(scene,&c)==HENKA_SUCCESS&&c.position.x==27);
    VERIFY(henka_camera_path_player_abandon(player)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_destroy(player)==HENKA_SUCCESS);player=NULL;
    VERIFY(henka_camera_path_player_begin(single,scene,&player)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_get(player,&state,&elapsed,&duration)==HENKA_SUCCESS&&state==HENKA_CAMERA_PATH_COMPLETED&&duration==0);
    VERIFY(henka_camera_path_player_validate_pose(player)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_cancel(player)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_camera(scene,&c)==HENKA_SUCCESS&&c.position.x==27);
    VERIFY(henka_camera_path_player_destroy(player)==HENKA_SUCCESS);player=NULL;
    ok=true;
cleanup:
    henka_memory_test_disable_failures();
    if(player){(void)henka_camera_path_player_abandon(player);(void)henka_camera_path_player_destroy(player);}
    henka_scene_destroy(scene);
    henka_camera_path_destroy(path);
    henka_camera_path_destroy(single);
    henka_camera_path_destroy(extreme);
    henka_camera_path_destroy(wrapped);
    if (henka_memory_get_allocation_count()!=baseline) ok=false;
    if (ok) puts("camera path headless PASS");
    return ok?0:1;
}
