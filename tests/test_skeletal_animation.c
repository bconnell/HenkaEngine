#include "../engine/src/core/memory_internal.h"
#include <henka/skeletal_animation.h>
#include <henka/skeletal_clip_asset.h>
#include <henka/skeleton_asset.h>
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Skeletal clip line %d: %s\n", \
    __LINE__,#x); return false; } } while (0)

static bool make_rig_count(henka_skeleton* rig,uint32_t count)
{
    for (uint32_t i=0U;i<count;++i)
    {
        henka_skeleton_bone b={0};
        (void)snprintf(b.name,sizeof(b.name),"joint%u",(unsigned int)i);
        b.parent=i?0U:HENKA_SKELETON_NO_PARENT;
        b.rest=henka_transform_identity();b.rest.position.y=(float)i;b.length=1.0f;
        uint32_t index;
        CHECK(henka_skeleton_append(rig,&b,&index)==HENKA_SUCCESS);
    }
    return true;
}

static bool make_rig(henka_skeleton* rig)
{return make_rig_count(rig,2U);}

static bool near(float a,float b)
{return fabsf(a-b)<0.0001f;}

static henka_skeletal_key make_key(uint32_t bone,uint32_t tick,float x)
{
    henka_skeletal_key key={0};
    key.bone=bone;key.tick=tick;key.local=henka_transform_identity();
    key.local.position.x=x;key.interpolation=HENKA_SKELETAL_LINEAR;
    return key;
}

static bool test_sampling_and_edits(void)
{
    henka_skeleton rig={0};
    CHECK(make_rig(&rig));
    henka_skeletal_clip* clip=NULL;
    CHECK(henka_skeletal_clip_create(&rig,1000U,&clip)==HENKA_SUCCESS);
    henka_skeletal_key end=make_key(0U,1000U,10.0f);
    end.local.rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},1.57079632679f);
    henka_skeletal_key start=make_key(0U,0U,0.0f);
    CHECK(henka_skeletal_clip_set_key(clip,&end)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_set_key(clip,&start)==HENKA_SUCCESS);
    henka_skeleton_pose pose={0};
    CHECK(henka_skeletal_clip_sample(clip,500U,HENKA_SKELETAL_CLAMP,&pose)==HENKA_SUCCESS);
    CHECK(near(pose.local[0].position.x,5.0f));
    CHECK(near(pose.local[0].rotation.z,0.38268343f));
    CHECK(near(pose.local[0].rotation.w,0.92387953f));
    CHECK(pose.local[1].position.y==1.0f);
    CHECK(henka_skeletal_clip_sample(clip,1500U,HENKA_SKELETAL_LOOP,&pose)==HENKA_SUCCESS);
    CHECK(near(pose.local[0].position.x,5.0f));
    CHECK(henka_skeletal_clip_sample(clip,1250U,HENKA_SKELETAL_PING_PONG,&pose)==HENKA_SUCCESS);
    CHECK(near(pose.local[0].position.x,7.5f));
    CHECK(henka_skeletal_clip_sample(clip,UINT64_MAX,HENKA_SKELETAL_CLAMP,&pose)==HENKA_SUCCESS);
    CHECK(pose.local[0].position.x==10.0f);
    CHECK(henka_skeletal_clip_sample(clip,UINT64_MAX,HENKA_SKELETAL_LOOP,&pose)==HENKA_SUCCESS);
    CHECK(near(pose.local[0].position.x,(float)(UINT64_MAX%1000U)/100.0f));
    CHECK(henka_skeletal_clip_set_duration(clip,999U)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skeletal_clip_get_duration(clip)==1000U);
    CHECK(henka_skeletal_clip_move_key(clip,0U,1000U,0U)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skeletal_clip_move_key(clip,0U,1000U,750U)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_set_duration(clip,750U)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_sample(clip,375U,HENKA_SKELETAL_CLAMP,&pose)==HENKA_SUCCESS);
    CHECK(near(pose.local[0].position.x,5.0f));
    start.interpolation=HENKA_SKELETAL_STEP;
    CHECK(henka_skeletal_clip_set_key(clip,&start)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_sample(clip,749U,HENKA_SKELETAL_CLAMP,&pose)==HENKA_SUCCESS);
    CHECK(pose.local[0].position.x==0.0f);
    CHECK(henka_skeletal_clip_sample(clip,750U,HENKA_SKELETAL_CLAMP,&pose)==HENKA_SUCCESS);
    CHECK(pose.local[0].position.x==10.0f);
    CHECK(henka_skeletal_clip_remove_key(clip,0U,750U)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_get_key_count(clip)==1U);
    start.local.rotation=(henka_quat){0};
    CHECK(henka_skeletal_clip_set_key(clip,&start)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_skeletal_clip_get_key_count(clip)==1U);
    CHECK(henka_skeletal_rigs_match(&rig,henka_skeletal_clip_get_skeleton(clip)));
    rig.bones[1].rest.position.y=2.0f;
    CHECK(!henka_skeletal_rigs_match(&rig,henka_skeletal_clip_get_skeleton(clip)));
    henka_skeleton_pose_destroy(&pose);
    henka_skeletal_clip_destroy(clip);
    henka_skeleton_destroy(&rig);
    return true;
}

static bool test_blend(void)
{
    henka_skeleton rig={0};
    CHECK(make_rig(&rig));
    henka_skeleton_pose a={0},b={0};
    CHECK(henka_skeleton_rest_pose(&rig,&a)==HENKA_SUCCESS);
    CHECK(henka_skeleton_pose_clone(&a,&b)==HENKA_SUCCESS);
    b.local[0].position.x=8.0f;b.local[1].position.x=10.0f;
    b.local[0].rotation=(henka_quat){0,0,0,-1};
    const float mask[]={0.5f,0.0f};
    CHECK(henka_skeletal_pose_blend(&rig,&a,&b,0.5f,mask,2U,&a)==HENKA_SUCCESS);
    CHECK(near(a.local[0].position.x,2.0f) && a.local[1].position.x==0.0f);
    CHECK(near(fabsf(a.local[0].rotation.w),1.0f));
    const float invalid[]={1.0f,NAN};
    CHECK(henka_skeletal_pose_blend(&rig,&a,&b,1.0f,invalid,2U,&a)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(near(a.local[0].position.x,2.0f) && a.local[1].position.x==0.0f);
    CHECK(henka_skeletal_pose_blend(&rig,&a,&b,1.0f,NULL,0U,&a)==HENKA_SUCCESS);
    CHECK(a.local[1].position.x==10.0f);
    henka_skeleton_pose_destroy(&a);
    henka_skeleton_pose_destroy(&b);
    henka_skeleton_destroy(&rig);
    return true;
}

static bool test_capacity(void)
{
    henka_skeleton rig={0};
    CHECK(make_rig(&rig));
    henka_skeletal_clip* clip=NULL;
    const uint32_t keys=8193U; /* Regression workload, not a product cap. */
    CHECK(henka_skeletal_clip_create(&rig,keys+1U,&clip)==HENKA_SUCCESS);
    for (uint32_t i=0U;i<keys;++i)
    {
        const henka_skeletal_key k=make_key(0U,i,(float)i);
        CHECK(henka_skeletal_clip_set_key(clip,&k)==HENKA_SUCCESS);
    }
    henka_skeletal_key extra=make_key(1U,0U,1.0f);
    CHECK(henka_skeletal_clip_set_key(clip,&extra)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_get_key_count(clip)==(size_t)keys+1U);
    extra.bone=0U;extra.tick=0U;
    CHECK(henka_skeletal_clip_set_key(clip,&extra)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_move_key(clip,0U,0U,keys)==HENKA_SUCCESS);
    henka_skeletal_key last;
    CHECK(henka_skeletal_clip_get_key(clip,keys-1U,&last)==HENKA_SUCCESS);
    CHECK(last.tick==keys && last.local.position.x==1.0f);
    size_t first,end,index;
    CHECK(henka_skeletal_clip_get_track_range(clip,0U,&first,&end)==HENKA_SUCCESS);
    CHECK(first==0U && end==keys);
    CHECK(henka_skeletal_clip_get_track_range(clip,1U,&first,&end)==HENKA_SUCCESS);
    CHECK(first==keys && end==(size_t)keys+1U);
    CHECK(henka_skeletal_clip_lower_bound(clip,0U,4097U,&index)==HENKA_SUCCESS);
    CHECK(index==4096U);
    henka_skeleton_pose pose={0};
    CHECK(henka_skeletal_clip_sample(clip,4097U,HENKA_SKELETAL_CLAMP,&pose)==HENKA_SUCCESS);
    CHECK(pose.local[0].position.x==4097.0f && pose.local[1].position.x==1.0f);
    henka_skeleton_pose_destroy(&pose);
    henka_skeletal_clip_destroy(clip);
    henka_skeleton_destroy(&rig);
    return true;
}

static FILE* exclusive_file(const char* path)
{
#if defined(_WIN32)
    FILE* f=NULL;
    if (fopen_s(&f,path,"wbx")!=0) return NULL;
    return f;
#else
    return fopen(path,"wbx");
#endif
}

static bool test_asset(void)
{
    const char* path="skeletal-clip-test.hclip";
    henka_skeleton rig={0};
    if (!make_rig_count(&rig,300U)) {henka_skeleton_destroy(&rig);return false;}
    FILE* file=exclusive_file(path);
    if (!file) {henka_skeleton_destroy(&rig);return false;}
    bool ok=fclose(file)==0;
    henka_skeletal_clip* clip=NULL,*loaded=NULL;
    henka_settings* settings=NULL;
    const henka_skeletal_key key=make_key(299U,17U,0.33333334f);
    if (ok) ok=henka_skeletal_clip_create(&rig,1000U,&clip)==HENKA_SUCCESS;
    if (ok) ok=henka_skeletal_clip_set_key(clip,&key)==HENKA_SUCCESS;
    if (ok) ok=henka_skeletal_clip_save_file(clip,path)==HENKA_SUCCESS;
    if (ok) ok=henka_skeletal_clip_load_file(path,&loaded)==HENKA_SUCCESS;
    if (ok) ok=henka_skeletal_rigs_match(&rig,henka_skeletal_clip_get_skeleton(loaded));
    henka_skeletal_key decoded;
    if (ok) ok=henka_skeletal_clip_get_key(loaded,0U,&decoded)==HENKA_SUCCESS &&
        decoded.bone==key.bone && decoded.tick==key.tick && decoded.local.position.x==key.local.position.x;
    henka_skeletal_clip_destroy(loaded);loaded=NULL;
    if (ok) ok=henka_settings_create(&settings)==HENKA_SUCCESS;
    if (ok) ok=henka_settings_load_file(settings,path)==HENKA_SUCCESS;
    if (ok) ok=henka_settings_set_string(settings,"clip.count","00000002")==HENKA_SUCCESS;
    if (ok) ok=henka_settings_set_string(settings,"clip.key.1",
        henka_settings_get_string(settings,"clip.key.0",""))==HENKA_SUCCESS;
    if (ok) ok=henka_settings_save_file(settings,path)==HENKA_SUCCESS;
    if (ok) ok=henka_skeletal_clip_load_file(path,&loaded)==HENKA_ERROR_ASSET_SOURCE && !loaded;
    henka_settings_destroy(settings);
    henka_skeletal_clip_destroy(loaded);
    henka_skeletal_clip_destroy(clip);
    henka_skeleton_destroy(&rig);
    if (remove(path)!=0) ok=false;
    return ok;
}

static bool test_streamed_asset(void)
{
    const char* path="skeletal-clip-large-test.hclip";
    FILE* file=exclusive_file(path);
    if (!file) return false;
    bool ok=fclose(file)==0;
    henka_skeleton rig={0};
    henka_skeletal_clip* clip=NULL,*loaded=NULL;
    const uint32_t count=8193U;
    if (ok) ok=make_rig_count(&rig,300U);
    if (ok) ok=henka_skeletal_clip_create(&rig,count,&clip)==HENKA_SUCCESS;
    for (uint32_t i=0U;i<count && ok;++i)
    {
        const henka_skeletal_key key=make_key(299U,i,(float)i/3.0f);
        ok=henka_skeletal_clip_set_key(clip,&key)==HENKA_SUCCESS;
    }
    if (ok) ok=henka_skeletal_clip_save_file(clip,path)==HENKA_SUCCESS;
    if (ok)
    {
#ifdef _WIN32
        if (fopen_s(&file,path,"rb")!=0) file=NULL;
#else
        file=fopen(path,"rb");
#endif
        if (!file) ok=false;
        else
        {
            char magic[4];
            ok=fread(magic,1U,sizeof(magic),file)==sizeof(magic) &&
                memcmp(magic,"HCL2",4U)==0;
            if (fclose(file)!=0) ok=false;
        }
    }
    if (ok) ok=henka_skeletal_clip_load_file(path,&loaded)==HENKA_SUCCESS;
    if (ok) ok=henka_skeletal_clip_get_key_count(loaded)==count &&
        henka_skeletal_rigs_match(&rig,henka_skeletal_clip_get_skeleton(loaded));
    if (ok)
    {
        henka_skeletal_key original,decoded;
        ok=henka_skeletal_clip_get_key(clip,count-1U,&original)==HENKA_SUCCESS &&
            henka_skeletal_clip_get_key(loaded,count-1U,&decoded)==HENKA_SUCCESS &&
            decoded.bone==299U && decoded.tick==original.tick && decoded.local.position.x==original.local.position.x;
    }
    if (ok)
    {
        henka_skeletal_clip* retained=loaded;
        ok=henka_skeletal_clip_load_file(path,&loaded)==HENKA_ERROR_INVALID_ARGUMENT &&
            loaded==retained;
    }
    henka_skeleton_pose pose={0};
    if (ok) ok=henka_skeletal_clip_sample(loaded,count-1U,HENKA_SKELETAL_CLAMP,&pose)==HENKA_SUCCESS &&
        pose.count==300U && pose.local[299U].position.x==(float)(count-1U)/3.0f;
    henka_skeleton_pose_destroy(&pose);
    henka_skeletal_clip_destroy(loaded);loaded=NULL;
    if (ok)
    {
#ifdef _WIN32
        if (fopen_s(&file,path,"ab")!=0) file=NULL;
#else
        file=fopen(path,"ab");
#endif
        if (!file) ok=false;
        else
        {
            ok=fputc('X',file)!=EOF;
            if (fclose(file)!=0) ok=false;
        }
    }
    if (ok) ok=henka_skeletal_clip_load_file(path,&loaded)==HENKA_ERROR_ASSET_SOURCE && !loaded;
    if (ok) ok=henka_skeletal_clip_save_file(clip,path)==HENKA_SUCCESS &&
        henka_skeletal_clip_load_file(path,&loaded)==HENKA_SUCCESS;
    henka_skeletal_clip_destroy(loaded);
    henka_skeletal_clip_destroy(clip);
    henka_skeleton_destroy(&rig);
    if (remove(path)!=0) ok=false;
    CHECK(ok);
    return true;
}

static bool test_expanded_legacy_asset(void)
{
    const char* path="skeletal-clip-expanded-legacy-test.hclip";
    FILE* file=exclusive_file(path);
    if (!file) return false;
    bool ok=fclose(file)==0;
    henka_skeleton rig={0};
    henka_settings* settings=NULL;
    henka_skeletal_clip* loaded=NULL;
    if (ok) ok=make_rig(&rig) && henka_settings_create(&settings)==HENKA_SUCCESS;
    if (ok) ok=henka_skeleton_write_settings(&rig,settings)==HENKA_SUCCESS &&
        henka_settings_set_string(settings,"clip.version","1")==HENKA_SUCCESS &&
        henka_settings_set_string(settings,"clip.duration","00000801")==HENKA_SUCCESS &&
        henka_settings_set_string(settings,"clip.count","00000801")==HENKA_SUCCESS;
    /* Independent v1 fixture: identity local transform, ascending ticks,
     * one more record than the historical writer threshold. */
    for (unsigned i=0U;i<2049U && ok;++i)
    {
        char name[48],record[81];
        const int key_length=snprintf(name,sizeof(name),"clip.key.%u",i);
        const int length=snprintf(record,sizeof(record),
            "00000000%08x00000001"
            "000000000000000000000000"
            "0000000000000000000000003f800000",i);
        ok=key_length>0 && (size_t)key_length<sizeof(name) && length==80 &&
            henka_settings_set_string(settings,name,record)==HENKA_SUCCESS;
    }
    if (ok) ok=henka_settings_save_file(settings,path)==HENKA_SUCCESS &&
        henka_skeletal_clip_load_file(path,&loaded)==HENKA_SUCCESS;
    henka_skeletal_key key;
    if (ok) ok=henka_skeletal_clip_get_key_count(loaded)==2049U &&
        henka_skeletal_clip_get_key(loaded,2048U,&key)==HENKA_SUCCESS &&
        key.tick==2048U && key.bone==0U && key.local.rotation.w==1.0f;
    henka_skeletal_clip_destroy(loaded);loaded=NULL;
    if (ok) ok=henka_settings_set_string(settings,"clip.count","ffffffff")==HENKA_SUCCESS &&
        henka_settings_save_file(settings,path)==HENKA_SUCCESS &&
        henka_skeletal_clip_load_file(path,&loaded)==HENKA_ERROR_ASSET_SOURCE && !loaded;
    henka_skeletal_clip_destroy(loaded);
    henka_settings_destroy(settings);
    henka_skeleton_destroy(&rig);
    if (remove(path)!=0) ok=false;
    return ok;
}

static bool test_contact_intent(void)
{
    const char* path="skeletal-contact-test.hclip";
    FILE* file=exclusive_file(path);
    CHECK(file && fclose(file)==0);
    henka_skeleton rig={0};CHECK(make_rig_count(&rig,3U));
    henka_skeletal_clip *clip=NULL,*loaded=NULL;
    CHECK(henka_skeletal_clip_create(&rig,1000,&clip)==HENKA_SUCCESS);
    henka_skeletal_contact c={0,1,100,400,{0,-.08f,.025f},.75f};
    henka_memory_test_fail_after(0U);
    henka_result failed=henka_skeletal_clip_add_contact(clip,&c);
    henka_memory_test_disable_failures();
    CHECK(failed==HENKA_ERROR_OUT_OF_MEMORY && henka_skeletal_clip_get_contact_count(clip)==0U);
    CHECK(henka_skeletal_clip_add_contact(clip,&c)==HENKA_SUCCESS);
    henka_skeletal_contact bad=c;bad.root=2;
    CHECK(henka_skeletal_clip_add_contact(clip,&bad)==HENKA_ERROR_INVALID_ARGUMENT);
    bad=c;bad.sole.x=NAN;
    CHECK(henka_skeletal_clip_add_contact(clip,&bad)==HENKA_ERROR_INVALID_ARGUMENT);
    bad=c;bad.weight=0;
    CHECK(henka_skeletal_clip_add_contact(clip,&bad)==HENKA_ERROR_INVALID_ARGUMENT);
    bad=c;bad.end=1001;
    CHECK(henka_skeletal_clip_add_contact(clip,&bad)==HENKA_ERROR_INVALID_ARGUMENT);
    bad=c;bad.start=399;bad.end=600;
    CHECK(henka_skeletal_clip_add_contact(clip,&bad)==HENKA_ERROR_INVALID_ARGUMENT);
    bad.start=400;
    CHECK(henka_skeletal_clip_add_contact(clip,&bad)==HENKA_SUCCESS);
    bad=c;bad.effector=2;
    CHECK(henka_skeletal_clip_add_contact(clip,&bad)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_get_contact_count(clip)==3U);
    CHECK(henka_skeletal_clip_set_duration(clip,599)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skeletal_clip_save_file(clip,path)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_load_file(path,&loaded)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_get_contact_count(loaded)==3U);
    henka_skeletal_contact round;
    CHECK(henka_skeletal_clip_get_contact(loaded,0,&round)==HENKA_SUCCESS &&
        round.root==c.root && round.effector==c.effector && round.start==c.start && round.end==c.end &&
        round.sole.x==c.sole.x && round.sole.y==c.sole.y && round.sole.z==c.sole.z && round.weight==c.weight);
    henka_settings *a=NULL,*b=NULL;
    CHECK(henka_settings_create(&a)==HENKA_SUCCESS && henka_settings_create(&b)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_write_slot(clip,2,a)==HENKA_SUCCESS);
    henka_skeletal_clip_destroy(loaded);loaded=NULL;
#ifdef _WIN32
    if (fopen_s(&file,path,"ab")!=0) file=NULL;
#else
    file=fopen(path,"ab");
#endif
    CHECK(file && fputc('X',file)!=EOF && fclose(file)==0);
    CHECK(henka_skeletal_clip_load_file(path,&loaded)==HENKA_ERROR_ASSET_SOURCE && !loaded);
    CHECK(henka_skeletal_clip_save_file(clip,path)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_read_slot(a,2,&rig,&loaded)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_write_slot(loaded,2,b)==HENKA_SUCCESS && henka_settings_equal(a,b));
    henka_skeletal_clip_destroy(loaded);loaded=NULL;
    CHECK(henka_settings_remove(a,"animation.slot.2.contact.1")==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_read_slot(a,2,&rig,&loaded)==HENKA_ERROR_ASSET_SOURCE && !loaded);
    henka_settings_destroy(a);henka_settings_destroy(b);
    CHECK(henka_skeletal_clip_remove_contact(clip,1,100)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_remove_contact(clip,1,100)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_skeletal_clip_get_contact_count(clip)==2U);
    CHECK(henka_skeletal_clip_remove_contact(clip,1,400)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_remove_contact(clip,2,100)==HENKA_SUCCESS);
    CHECK(henka_skeletal_clip_get_contact_count(clip)==0U);
    henka_skeletal_clip_destroy(clip);henka_skeleton_destroy(&rig);
    CHECK(remove(path)==0);
    puts("contact intent: interval validation, allocation rollback, stream and slot roundtrip PASS");
    return true;
}

int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    return test_contact_intent() && test_sampling_and_edits() && test_blend() && test_capacity() && test_asset() && test_streamed_asset() && test_expanded_legacy_asset() &&
        henka_memory_get_allocation_count()==before?EXIT_SUCCESS:EXIT_FAILURE;
}
