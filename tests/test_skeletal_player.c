#include <henka/skeletal_player.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Skeletal player line %d: %s\n", \
    __LINE__,#x); return false; } } while (0)

static bool close_to(float a,float b)
{return fabsf(a-b)<0.0001f;}

static bool make_clip(henka_skeleton* rig,const char* name,float start,float end,
    henka_skeletal_clip** out)
{
    henka_skeleton_bone b={0};
    (void)snprintf(b.name,sizeof(b.name),"%s",name);
    b.parent=HENKA_SKELETON_NO_PARENT;b.rest=henka_transform_identity();b.length=1.0f;
    uint32_t index;
    CHECK(henka_skeleton_append(rig,&b,&index)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_create(rig,1000U,out)==HENKA_SUCCESS);
    henka_skeletal_key key={0};
    key.local=henka_transform_identity();key.interpolation=HENKA_SKELETAL_LINEAR;
    key.local.position.x=start;
    CHECK(henka_skeletal_clip_set_key(*out,&key)==HENKA_SUCCESS);
    key.tick=1000U;key.local.position.x=end;
    CHECK(henka_skeletal_clip_set_key(*out,&key)==HENKA_SUCCESS);
    return true;
}

static bool test_clocks(void)
{
    henka_skeleton rig={0};
    henka_skeletal_clip* clip=NULL;
    CHECK(make_clip(&rig,"root",0.0f,10.0f,&clip));
    henka_skeletal_player p={0};
    henka_skeleton_pose pose={0};
    CHECK(henka_skeletal_player_start(&p,clip,HENKA_SKELETAL_CLAMP,0U,true,&pose)==HENKA_SUCCESS);
    CHECK(p.playing && pose.local[0].position.x==0.0f);
    CHECK(henka_skeletal_player_advance(&p,250U,&pose)==HENKA_SUCCESS);
    CHECK(p.active_phase==250U && close_to(pose.local[0].position.x,2.5f));
    CHECK(henka_skeletal_player_set_playing(&p,false)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance(&p,UINT64_MAX,&pose)==HENKA_SUCCESS);
    CHECK(p.active_phase==250U && close_to(pose.local[0].position.x,2.5f));
    CHECK(henka_skeletal_player_set_playing(&p,true)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance(&p,UINT64_MAX,&pose)==HENKA_SUCCESS);
    CHECK(!p.playing && p.active_phase==1000U && pose.local[0].position.x==10.0f);
    CHECK(henka_skeletal_player_seek(&p,125U,&pose)==HENKA_SUCCESS && !p.playing);
    CHECK(close_to(pose.local[0].position.x,1.25f));
    CHECK(henka_skeletal_player_start(&p,clip,HENKA_SKELETAL_LOOP,900U,true,&pose)==HENKA_SUCCESS);
    henka_skeletal_player sub=p;
    CHECK(henka_skeletal_player_advance_subticks(&sub,100,0,0,.5,0,&pose)==HENKA_SUCCESS);
    CHECK(sub.active_phase==0 && close_to(pose.local[0].position.x,.005f));
    CHECK(henka_skeletal_player_advance_subticks(&sub,5,0,0,NAN,0,&pose)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_skeletal_player_advance_subticks(&sub,5,0,0,0,.5,&pose)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(sub.active_phase==0 && close_to(pose.local[0].position.x,.005f));
    CHECK(henka_skeletal_player_transition(&sub,clip,HENKA_SKELETAL_LOOP,100,10,&pose)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance_subticks(&sub,0,0,5,.25,.75,&pose)==HENKA_SUCCESS);
    CHECK(close_to(pose.local[0].position.x,.505f));
    CHECK(henka_skeletal_player_advance_subticks(&sub,0,0,5,.25,1,&pose)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(sub.fade_elapsed==5 && close_to(pose.local[0].position.x,.505f));
    CHECK(henka_skeletal_player_advance_subticks(&sub,0,0,5,.25,.75,&pose)==HENKA_SUCCESS);
    CHECK(!sub.incoming && close_to(pose.local[0].position.x,1.0075f));
    CHECK(henka_skeletal_player_advance(&p,UINT64_MAX,&pose)==HENKA_SUCCESS);
    CHECK(p.active_phase==(900U+UINT64_MAX%1000U)%1000U && p.playing);
    CHECK(close_to(pose.local[0].position.x,(float)p.active_phase/100.0f));
    CHECK(henka_skeletal_player_start(&p,clip,HENKA_SKELETAL_PING_PONG,900U,true,&pose)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance(&p,350U,&pose)==HENKA_SUCCESS);
    CHECK(p.active_phase==1250U && close_to(pose.local[0].position.x,7.5f));
    CHECK(henka_skeletal_player_start(&p,clip,(henka_skeletal_playback)99,0U,true,&pose)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(p.active_phase==1250U && close_to(pose.local[0].position.x,7.5f));
    henka_skeleton_pose_destroy(&pose);
    henka_skeletal_clip_destroy(clip);
    henka_skeleton_destroy(&rig);
    return true;
}

static bool test_transitions(void)
{
    henka_skeleton a={0},b={0},wrong={0};
    henka_skeletal_clip* first=NULL,*second=NULL,*invalid=NULL;
    CHECK(make_clip(&a,"root",0.0f,10.0f,&first));
    CHECK(make_clip(&b,"root",100.0f,110.0f,&second));
    CHECK(make_clip(&wrong,"other",20.0f,30.0f,&invalid));
    henka_skeletal_player p={0};
    henka_skeleton_pose pose={0};
    CHECK(henka_skeletal_player_start(&p,first,HENKA_SKELETAL_CLAMP,0U,true,&pose)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_transition(&p,invalid,HENKA_SKELETAL_CLAMP,0U,1000U,&pose)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(!p.incoming && pose.local[0].position.x==0.0f);
    CHECK(henka_skeletal_player_transition(&p,second,HENKA_SKELETAL_CLAMP,0U,1000U,&pose)==HENKA_SUCCESS);
    CHECK(p.incoming==second && p.fade_elapsed==0U && pose.local[0].position.x==0.0f);
    /* A stationary stride must not advance simply because time passes.
     * The incoming idle and the crossfade each have their own clock. */
    henka_skeletal_player held=p;
    henka_skeleton_pose sample={0};
    CHECK(henka_skeletal_player_advance_clocks(&held,0U,250U,500U,&sample)==HENKA_SUCCESS);
    CHECK(held.active_phase==0U && held.incoming_phase==250U && held.fade_elapsed==500U);
    CHECK(close_to(sample.local[0].position.x,51.25f));
    CHECK(henka_skeletal_player_set_playing(&held,false)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance_clocks(&held,UINT64_MAX,UINT64_MAX,UINT64_MAX,&sample)==HENKA_SUCCESS);
    CHECK(held.active_phase==0U && held.incoming_phase==250U && held.fade_elapsed==500U);
    CHECK(henka_skeletal_player_set_playing(&held,true)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance_clocks(&held,0U,0U,UINT64_MAX,&sample)==HENKA_SUCCESS);
    CHECK(!held.incoming && held.active==second && held.active_phase==250U);
    CHECK(close_to(sample.local[0].position.x,102.5f));
    henka_skeleton_pose_destroy(&sample);
    const henka_transform* before_pose=pose.local;
    henka_skeleton_pose empty={0};
    henka_memory_test_fail_after(0U);
    const henka_result denied=henka_skeletal_player_advance(&p,500U,&empty);
    henka_memory_test_disable_failures();
    CHECK(denied==HENKA_ERROR_OUT_OF_MEMORY && !empty.local && p.fade_elapsed==0U &&
        p.incoming==second && pose.local==before_pose && pose.local[0].position.x==0.0f);
    henka_memory_test_fail_after(0U);
    const henka_result reused=henka_skeletal_player_advance(&p,500U,&pose);
    henka_memory_test_disable_failures();
    CHECK(reused==HENKA_SUCCESS && pose.local==before_pose);
    CHECK(close_to(pose.local[0].position.x,55.0f) && p.fade_elapsed==500U);
    CHECK(henka_skeletal_player_seek(&p,0U,&pose)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skeletal_player_transition(&p,first,HENKA_SKELETAL_LOOP,0U,1U,&pose)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skeletal_player_set_playing(&p,false)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance(&p,500U,&pose)==HENKA_SUCCESS && p.fade_elapsed==500U);
    CHECK(close_to(pose.local[0].position.x,55.0f));
    CHECK(henka_skeletal_player_set_playing(&p,true)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance(&p,500U,&pose)==HENKA_SUCCESS);
    CHECK(p.active==second && !p.incoming && !p.playing && p.active_phase==1000U);
    CHECK(pose.local[0].position.x==110.0f);
    CHECK(henka_skeletal_player_start(&p,first,HENKA_SKELETAL_LOOP,900U,true,&pose)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_transition(&p,second,HENKA_SKELETAL_PING_PONG,1900U,UINT64_MAX,&pose)==HENKA_SUCCESS);
    CHECK(henka_skeletal_player_advance(&p,UINT64_MAX-1U,&pose)==HENKA_SUCCESS);
    CHECK(p.incoming==second && p.fade_elapsed==UINT64_MAX-1U);
    CHECK(henka_skeletal_player_advance(&p,UINT64_MAX,&pose)==HENKA_SUCCESS);
    CHECK(p.active==second && !p.incoming && p.playing && p.active_phase<2000U);
    /* Arrange a zero incoming position one tick before the crossfade ends. */
    const uint64_t durations[]={UINT64_C(1000000000),UINT64_MAX};
    for (size_t i=0U;i<2U;++i)
    {
        const uint64_t duration=durations[i];
        const uint64_t start=1000U-(duration-1U)%1000U;
        CHECK(henka_skeletal_player_start(&p,second,HENKA_SKELETAL_LOOP,0U,true,&pose)==HENKA_SUCCESS);
        CHECK(henka_skeletal_player_transition(&p,first,HENKA_SKELETAL_LOOP,start,duration,&pose)==HENKA_SUCCESS);
        CHECK(henka_skeletal_player_advance(&p,duration-1U,&pose)==HENKA_SUCCESS);
        CHECK(p.incoming==first && p.incoming_phase==0U);
        const double scaled=(double)pose.local[0].position.x*(double)duration;
        CHECK(scaled>100.0 && scaled<110.0);
        CHECK(henka_skeletal_player_advance(&p,1U,&pose)==HENKA_SUCCESS);
        CHECK(p.active==first && !p.incoming && p.active_phase==1U);
    }
    henka_skeleton_pose_destroy(&pose);
    henka_skeletal_clip_destroy(first);henka_skeletal_clip_destroy(second);henka_skeletal_clip_destroy(invalid);
    henka_skeleton_destroy(&a);henka_skeleton_destroy(&b);henka_skeleton_destroy(&wrong);
    return true;
}

static bool test_large_fused_sampling(void)
{
    henka_skeleton rig={0};
    for (uint32_t i=0U;i<300U;++i)
    {
        henka_skeleton_bone bone={0};
        (void)snprintf(bone.name,sizeof(bone.name),"joint%u",(unsigned)i);
        bone.parent=i?i-1U:HENKA_SKELETON_NO_PARENT;
        bone.rest=henka_transform_identity();
        bone.rest.position.y=(float)i;
        bone.length=1.0f;
        uint32_t index;
        CHECK(henka_skeleton_append(&rig,&bone,&index)==HENKA_SUCCESS && index==i);
    }
    henka_skeletal_clip* a=NULL,*b=NULL;
    CHECK(henka_skeletal_clip_create(&rig,1000U,&a)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_create(&rig,2000U,&b)==HENKA_SUCCESS);
    henka_skeletal_key key={0};
    key.local=henka_transform_identity();key.interpolation=HENKA_SKELETAL_LINEAR;
    key.bone=299U;key.tick=1000U;key.local.position.x=8.0f;
    CHECK(henka_skeletal_clip_set_key(a,&key)==HENKA_SUCCESS);
    key.bone=128U;key.tick=0U;key.local.position.x=2.0f;
    CHECK(henka_skeletal_clip_set_key(b,&key)==HENKA_SUCCESS);
    key.tick=2000U;key.local.position.x=18.0f;
    CHECK(henka_skeletal_clip_set_key(b,&key)==HENKA_SUCCESS);
    henka_skeleton_pose pose={0},first={0},second={0},expected={0};
    henka_skeletal_player player={0};
    CHECK(henka_skeletal_player_start(&player,a,HENKA_SKELETAL_CLAMP,0U,true,&pose)==HENKA_SUCCESS);
    henka_transform* storage=pose.local;
    CHECK(henka_skeletal_player_transition(&player,b,HENKA_SKELETAL_LOOP,0U,1000U,&pose)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_sample(a,500U,HENKA_SKELETAL_CLAMP,&first)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_sample(b,500U,HENKA_SKELETAL_LOOP,&second)==HENKA_SUCCESS);
    CHECK(henka_skeletal_pose_blend(&rig,&first,&second,0.5f,NULL,0U,&expected)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    const henka_result reused=henka_skeletal_player_advance(&player,500U,&pose);
    henka_memory_test_disable_failures();
    CHECK(reused==HENKA_SUCCESS && pose.local==storage && pose.count==300U);
    for (size_t i=0U;i<pose.count;++i)
    {
        CHECK(close_to(pose.local[i].position.x,expected.local[i].position.x));
        CHECK(close_to(pose.local[i].position.y,expected.local[i].position.y));
        CHECK(close_to(pose.local[i].position.z,expected.local[i].position.z));
        CHECK(close_to(pose.local[i].rotation.w,expected.local[i].rotation.w));
    }
    henka_memory_test_fail_after(0U);
    const henka_result completed=henka_skeletal_player_advance(&player,500U,&pose);
    henka_memory_test_disable_failures();
    CHECK(completed==HENKA_SUCCESS && pose.local==storage && player.active==b && !player.incoming);
    henka_skeleton_pose_destroy(&pose);henka_skeleton_pose_destroy(&first);
    henka_skeleton_pose_destroy(&second);henka_skeleton_pose_destroy(&expected);
    henka_skeletal_clip_destroy(a);henka_skeletal_clip_destroy(b);henka_skeleton_destroy(&rig);
    return true;
}

int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    return test_clocks() && test_transitions() && test_large_fused_sampling() &&
        henka_memory_get_allocation_count()==before?EXIT_SUCCESS:EXIT_FAILURE;
}
