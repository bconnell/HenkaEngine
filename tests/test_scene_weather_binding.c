#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#include <unistd.h>
#endif
#include <henka/scene_document.h>
#include <henka/weather_track.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"weather binding line %d: %s\n",__LINE__,#x);goto cleanup;} } while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_weather_track track;
static unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES];
static FILE* test_open(const char* path,const char* mode)
{
#if defined(_WIN32)
    FILE* f=NULL;
    return fopen_s(&f,path,mode)==0?f:NULL;
#else
    return fopen(path,mode);
#endif
}
static bool version_is(const char* path,uint32_t version)
{
    FILE* file=test_open(path,"rb");
    unsigned char header[8];
    if(!file) return false;
    const size_t n=fread(header,1U,sizeof(header),file);
    const int status=fclose(file);
    return n==sizeof(header)&&status==0&&memcmp(header,"HSCN",4U)==0&&
        ((uint32_t)header[4]|(uint32_t)header[5]<<8U|(uint32_t)header[6]<<16U|(uint32_t)header[7]<<24U)==version;
}
static bool corrupt_tail(const char* path,size_t offset,unsigned char value)
{
    FILE* file=test_open(path,"rb");
    unsigned char* data=NULL;
    bool ok=false;
    if(!file||fseek(file,0,SEEK_END)!=0) goto done;
    const long end=ftell(file);
    if(end<40L||(size_t)end<=offset||offset==0U||fseek(file,0,SEEK_SET)!=0) goto done;
    const size_t size=(size_t)end;
    data=henka_malloc(size);
    if(!data||fread(data,1U,size,file)!=size) goto done;
    {const int close_status=fclose(file);file=NULL;if(close_status!=0)goto done;}
    data[size-offset]=value;
    uint32_t crc=UINT32_MAX;
    for(size_t i=40U;i<size;++i)
    {
        crc^=data[i];
        for(unsigned int j=0U;j<8U;++j) crc=(crc>>1U)^((crc&1U)?UINT32_C(0xedb88320):0U);
    }
    crc=~crc;
    for(unsigned int j=0U;j<4U;++j) data[32U+j]=(unsigned char)(crc>>(8U*j));
    file=test_open(path,"wb");
    if(!file)goto done;
    ok=fwrite(data,1U,size,file)==size;
done:
    if(file&&fclose(file)!=0)ok=false;
    henka_free(data);
    return ok;
}
int main(void)
{
    const char* root="build/test_tmp";
    const char* track_file="scene-binding-native-test.hwtk";
    const char* track_path="build/test_tmp/scene-binding-native-test.hwtk";
    const char* scene_file="scene-binding-native-test.hscene";
    const char* scene_path="build/test_tmp/scene-binding-native-test.hscene";
    henka_scene_document *document=NULL,*reopened=NULL,*sentinel=NULL;
    henka_scene_environment_desc env=henka_scene_environment_default(),read_env;
    henka_scene_document_weather_binding binding;
    henka_scene_precipitation_desc precipitation;
    const size_t before=henka_memory_get_allocation_count();
    bool owns_track=false,owns_scene=false,equal=false;
#if !defined(_WIN32)
    bool owns_link=false;
    const char* link_path="build/test_tmp/scene-binding-native-link.hwtk";
#endif
    FILE* file=NULL;
    int result=1;
    OK(henka_path_ensure_parent_directory(track_path));
    file=test_open(track_path,"wbx"); CHECK(file!=NULL); owns_track=true;
    {const int close_status=fclose(file);file=NULL;CHECK(close_status==0);}
    file=test_open(scene_path,"wbx"); CHECK(file!=NULL); owns_scene=true;
    {const int close_status=fclose(file);file=NULL;CHECK(close_status==0);}
    track.ticks_per_second=60U;track.count=2U;
    track.keys[0].curve=HENKA_SCENE_WEATHER_LINEAR;
    track.keys[1].tick=120U;
    track.keys[1].state.precipitation.rain=1.0f;
    track.keys[1].state.aerial_perspective_density=0.02f;
    OK(henka_weather_track_save(&track,root,track_file,bytes,sizeof(bytes)));
    OK(henka_scene_document_create(&document));
    OK(henka_scene_document_create(&reopened));
    OK(henka_scene_document_create(&sentinel));
    OK(henka_scene_document_save_file(document,root,scene_file));
    CHECK(version_is(scene_path,HENKA_SCENE_DOCUMENT_INLINE_LIGHT_FORMAT_VERSION));
    OK(henka_scene_document_load_file(reopened,root,scene_file));
    OK(henka_scene_document_get_weather_binding(reopened,&binding));
    CHECK(!binding.relative_path[0]&&binding.initial_tick==0U);
    env.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL; env.time_of_day_hours=17.25f;
    OK(henka_scene_document_set_environment(document,env));
    CHECK(henka_scene_document_bind_weather(document,root,"../escape.hwtk",60U)!=HENKA_SUCCESS);
    CHECK(henka_scene_document_bind_weather(document,root,"/external.hwtk",60U)!=HENKA_SUCCESS);
    CHECK(henka_scene_document_bind_weather(document,root,track_file,121U)!=HENKA_SUCCESS);
#if !defined(_WIN32)
    CHECK(symlink(track_file,link_path)==0);owns_link=true;
    CHECK(henka_scene_document_bind_weather(document,root,"scene-binding-native-link.hwtk",60U)!=HENKA_SUCCESS);
#endif
    OK(henka_scene_document_bind_weather(document,root,track_file,60U));
    CHECK(henka_scene_document_save_file(document,root,track_file)==HENKA_ERROR_INVALID_ARGUMENT);
    OK(henka_scene_document_get_weather_binding(document,&binding));
    CHECK(strcmp(binding.relative_path,track_file)==0&&binding.initial_tick==60U);
    OK(henka_scene_document_get_precipitation(document,&precipitation));CHECK(precipitation.rain==0.5f);
    OK(henka_scene_document_get_environment(document,&read_env));
    CHECK(read_env.time_of_day_hours==17.25f&&read_env.aerial_perspective_density==0.01f);
    OK(henka_scene_document_save_file(document,root,scene_file));
    CHECK(version_is(scene_path,HENKA_SCENE_DOCUMENT_WEATHER_BINDING_FORMAT_VERSION));
    /* Cold document reopen is the ordinary native HSCN file decoder. */
    henka_scene_document_destroy(reopened);reopened=NULL;
    OK(henka_scene_document_create(&reopened));
    OK(henka_scene_document_load_file(reopened,root,scene_file));
    OK(henka_scene_document_content_equal(document,reopened,&equal));CHECK(equal);
    OK(henka_scene_document_copy(sentinel,reopened));
    /* Exercise failures in every binding allocation until the first
     * successful transaction; each rejected candidate leaves prior state. */
    size_t failures=0U;
    bool bound=false;
    for(size_t budget=0U;budget<64U;++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result bind_result=henka_scene_document_bind_weather(document,root,track_file,90U);
        henka_memory_test_disable_failures();
        if(bind_result==HENKA_SUCCESS) {bound=true;break;}
        ++failures;
        OK(henka_scene_document_content_equal(sentinel,document,&equal));CHECK(equal);
    }
    CHECK(bound&&failures>0U);
    printf("Binding allocation failure rollback checkpoints: %zu\n",failures);
    OK(henka_scene_document_copy(document,sentinel));
    /* Repaired payload CRC cannot admit a hidden NUL in the reference or
     * an out-of-range initial cursor. Restore only our owned test file. */
    CHECK(corrupt_tail(scene_path,8U+strlen(track_file),0U));
    CHECK(henka_scene_document_load_file(reopened,root,scene_file)!=HENKA_SUCCESS);
    OK(henka_scene_document_content_equal(sentinel,reopened,&equal));CHECK(equal);
    OK(henka_scene_document_save_file(document,root,scene_file));
    CHECK(corrupt_tail(scene_path,1U,255U));
    CHECK(henka_scene_document_load_file(reopened,root,scene_file)!=HENKA_SUCCESS);
    OK(henka_scene_document_content_equal(sentinel,reopened,&equal));CHECK(equal);
    OK(henka_scene_document_save_file(document,root,scene_file));

    /* A conflicting live sample cannot replace the existing bound scene file. */
    precipitation.rain=0.25f;OK(henka_scene_document_set_precipitation(document,precipitation));
    CHECK(henka_scene_document_save_file(document,root,scene_file)==HENKA_ERROR_INVALID_STATE);
    OK(henka_scene_document_load_file(reopened,root,scene_file));
    OK(henka_scene_document_content_equal(sentinel,reopened,&equal));CHECK(equal);
    OK(henka_scene_document_copy(document,sentinel));
    /* Change valid asset at the initial sample: fail closed, no silent drift. */
    track.keys[1].state.precipitation.rain=0.75f;
    OK(henka_weather_track_save(&track,root,track_file,bytes,sizeof(bytes)));
    CHECK(henka_scene_document_load_file(reopened,root,scene_file)==HENKA_ERROR_INVALID_STATE);
    OK(henka_scene_document_content_equal(sentinel,reopened,&equal));CHECK(equal);
    CHECK(remove(track_path)==0);owns_track=false;
    CHECK(henka_scene_document_load_file(reopened,root,scene_file)!=HENKA_SUCCESS);
    OK(henka_scene_document_content_equal(sentinel,reopened,&equal));CHECK(equal);
    file=test_open(track_path,"wbx");CHECK(file!=NULL);owns_track=true;
    CHECK(fputc(1,file)==1);
    {const int close_status=fclose(file);file=NULL;CHECK(close_status==0);}
    CHECK(henka_scene_document_load_file(reopened,root,scene_file)!=HENKA_SUCCESS);
    OK(henka_scene_document_content_equal(sentinel,reopened,&equal));CHECK(equal);
    track.keys[1].state.precipitation.rain=1.0f;
    OK(henka_weather_track_save(&track,root,track_file,bytes,sizeof(bytes)));
    OK(henka_scene_document_load_file(reopened,root,scene_file));
    read_env.time_of_day_enabled=true;
    OK(henka_scene_document_set_environment(document,read_env));
    CHECK(henka_scene_document_bind_weather(document,root,track_file,60U)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_scene_document_save_file(document,root,scene_file)==HENKA_ERROR_INVALID_STATE);
    OK(henka_scene_document_bind_weather(document,root,"",0U));
    OK(henka_scene_document_save_file(document,root,scene_file));
    CHECK(version_is(scene_path,HENKA_SCENE_DOCUMENT_PRECIPITATION_FORMAT_VERSION));
    OK(henka_scene_document_load_file(reopened,root,scene_file));
    OK(henka_scene_document_get_weather_binding(reopened,&binding));CHECK(!binding.relative_path[0]);
    result=0;
cleanup:
    henka_memory_test_disable_failures();
    if(file) (void)fclose(file);
#if !defined(_WIN32)
    if(owns_link) (void)remove(link_path);
#endif
    if(owns_scene) (void)remove(scene_path);
    if(owns_track) (void)remove(track_path);
    henka_scene_document_destroy(sentinel);henka_scene_document_destroy(reopened);henka_scene_document_destroy(document);
    if(henka_memory_get_allocation_count()!=before) return 1;
    if(!result) puts("HSCN v38 native HWTK binding exact roundtrip, dependency/clock rejection, legacy unbound and rollback PASS");
    return result;
}
