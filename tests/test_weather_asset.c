#include <henka/weather_track.h>
#include <henka/persistence.h>
#include "../engine/src/scene/scene_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"weather asset line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_weather_track track,scratch,decoded,saved;
static unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES],again[HENKA_WEATHER_TRACK_MAX_BYTES];
static void repair_crc(unsigned char* data,size_t size)
{
    uint32_t crc=UINT32_MAX;
    for (size_t i=0U;i<size-4U;++i)
    {
        crc^=data[i];
        for (unsigned int j=0U;j<8U;++j) crc=(crc>>1U)^((crc&1U)?UINT32_C(0xedb88320):0U);
    }
    crc=~crc;
    for (unsigned int i=0U;i<4U;++i) data[size-4U+i]=(unsigned char)(crc>>(8U*i));
}
static FILE* test_open(const char* path,const char* mode)
{
#if defined(_WIN32)
    FILE* file=NULL;
    if (fopen_s(&file,path,mode)!=0) return NULL;
    return file;
#else
    return fopen(path,mode);
#endif
}
static int test_file(void)
{
    const char* root="./build/test_tmp";
    const char* relative="weather-asset-test.hwtk";
    const char* path="./build/test_tmp/weather-asset-test.hwtk";
    const char* temp="./build/test_tmp/weather-asset-test.hwtk.hwtk-tmp";
    FILE* file=NULL;
    bool owns_file=false,owns_temp=false;
    int result=1;
    memset(&track,0,sizeof(track));
    track.ticks_per_second=60; track.count=1;
    OK(henka_path_ensure_parent_directory(path));
    file=test_open(path,"wbx"); CHECK(file!=NULL); owns_file=true;
    { int status=fclose(file); file=NULL; CHECK(status==0); }
    OK(henka_weather_track_save(&track,root,relative,bytes,sizeof(bytes)));
    OK(henka_weather_track_load(root,relative,bytes,sizeof(bytes),&decoded,&scratch));
    CHECK(decoded.ticks_per_second==60U);
    saved=decoded;
    CHECK(henka_weather_track_load(root,relative,&decoded,sizeof(decoded),&decoded,&scratch)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&decoded,&saved,sizeof(decoded))==0);
    CHECK(henka_weather_track_load(root,relative,&scratch,sizeof(scratch),&decoded,&scratch)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&decoded,&saved,sizeof(decoded))==0);
    file=test_open(temp,"wbx"); CHECK(file!=NULL); owns_temp=true;
    CHECK(fputc(73,file)==73);
    { int status=fclose(file); file=NULL; CHECK(status==0); }
    track.ticks_per_second=120;
    CHECK(henka_weather_track_save(&track,root,relative,bytes,sizeof(bytes))==HENKA_ERROR_PLATFORM);
    file=test_open(temp,"rb"); CHECK(file!=NULL);
    CHECK(fgetc(file)==73 && fgetc(file)==EOF);
    { int status=fclose(file); file=NULL; CHECK(status==0); }
    OK(henka_weather_track_load(root,relative,bytes,sizeof(bytes),&decoded,&scratch));
    CHECK(decoded.ticks_per_second==60U);
    saved=decoded;
    CHECK(henka_weather_track_load(root,relative,bytes,16U,&decoded,&scratch)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(&decoded,&saved,sizeof(decoded))==0);
    CHECK(henka_weather_track_save(&track,root,"../escape.hwtk",bytes,sizeof(bytes))!=HENKA_SUCCESS);
    result=0;
cleanup:
    if (file) (void)fclose(file);
    if (owns_temp) (void)remove(temp);
    if (owns_file) (void)remove(path);
    return result;
}
int main(void)
{
    henka_scene* scene=NULL;
    henka_scene_environment_desc env=henka_scene_environment_default();
    henka_weather_player player={0};
    henka_scene_weather_state current;
    henka_weather_edit edits[2]={0};
    size_t n,m;
    int result=1;
    track.ticks_per_second=120; track.count=2; track.loop_period=200;
    track.keys[0].curve=HENKA_SCENE_WEATHER_LINEAR;
    track.keys[1].tick=100; track.keys[1].curve=HENKA_SCENE_WEATHER_SMOOTH;
    track.keys[1].state.clouds=henka_scene_cloud_default(); track.keys[1].state.clouds.enabled=true;
    track.keys[1].state.precipitation.rain=1;
    track.keys[1].state.precipitation.storm_strength=0.5f;
    OK(henka_weather_track_encode(&track,NULL,0,&n)); CHECK(n==244U);
    memset(bytes,0xa5,sizeof(bytes));
    CHECK(henka_weather_track_encode(&track,bytes,n-1U,&m)==HENKA_ERROR_LIMIT && m==n);
    for (size_t i=0U;i<n;++i) CHECK(bytes[i]==0xa5U);
    OK(henka_weather_track_encode(&track,bytes,sizeof(bytes),&n));
    CHECK(memcmp(bytes,"HWTK",4U)==0);
    OK(henka_weather_track_decode(bytes,n,&decoded,&scratch));
    OK(henka_weather_track_encode(&decoded,again,sizeof(again),&m));
    CHECK(n==m && memcmp(bytes,again,n)==0);
    saved=decoded;
    CHECK(henka_weather_track_encode(&decoded,&decoded,sizeof(decoded),&m)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_weather_track_encode(&decoded,NULL,0U,&decoded.count)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_weather_track_encode(&decoded,&m,sizeof(m),&m)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_weather_track_decode(bytes,n,&decoded,&decoded)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_weather_track_decode(&decoded,n,&decoded,&scratch)==HENKA_ERROR_INVALID_ARGUMENT);
    memcpy(&scratch,bytes,n);
    CHECK(henka_weather_track_decode(&scratch,n,&decoded,&scratch)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&scratch,bytes,n)==0);
    CHECK(memcmp(&decoded,&saved,sizeof(decoded))==0);
    for (size_t i=0U;i<n;++i)
    {
        CHECK(henka_weather_track_decode(bytes,i,&decoded,&scratch)==HENKA_ERROR_ASSET_SOURCE);
        bytes[i]^=1U;
        CHECK(henka_weather_track_decode(bytes,n,&decoded,&scratch)==HENKA_ERROR_ASSET_SOURCE);
        bytes[i]^=1U;
    }
    CHECK(memcmp(&decoded,&saved,sizeof(decoded))==0);
    { const size_t offsets[]={4U,8U,12U,24U+8U,24U+12U,24U+108U};
      for (size_t i=0U;i<sizeof(offsets)/sizeof(offsets[0]);++i)
      {
          memcpy(again,bytes,n);
          if (i==1U) memset(again+8U,0,4U);
          else if (i==5U) memset(again+offsets[i],0,8U);
          else again[offsets[i]]=255U;
          repair_crc(again,n);
          CHECK(henka_weather_track_decode(again,n,&decoded,&scratch)==HENKA_ERROR_ASSET_SOURCE);
          CHECK(memcmp(&decoded,&saved,sizeof(decoded))==0);
      }
    }
    OK(henka_scene_create(&scene)); env.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    OK(henka_scene_set_environment(scene,env));
    OK(henka_weather_player_seek(scene,&track,&player,50));
    OK(henka_scene_get_weather(scene,&current)); CHECK(current.precipitation.rain==0.5f);
    OK(henka_weather_player_advance(scene,&track,&player,UINT64_MAX));
    CHECK(player.tick==(50U+UINT64_MAX%200U)%200U);
    { uint64_t previous=player.tick,revision=scene->content_revision;
      scene->content_revision=UINT64_MAX;
      CHECK(henka_weather_player_seek(scene,&track,&player,100)==HENKA_ERROR_LIMIT);
      CHECK(player.tick==previous);
      scene->content_revision=revision;
    }
    track.loop_period=0;
    OK(henka_weather_player_advance(scene,&track,&player,UINT64_MAX)); CHECK(player.tick==100U);
    /* Invalid caller-owned headers and future keys must still be checked
     * even when seeking or advancing only within the first valid segment.
     * None may alter the live cursor, weather or either revision. */
    {
        henka_scene_weather_state prior={0}, observed={0};
        const uint64_t prior_tick=player.tick;
        const uint64_t prior_render=henka_scene_get_render_revision(scene);
        const uint64_t prior_content=scene->content_revision;
        OK(henka_scene_get_weather(scene,&prior));
        for (size_t invalid=0U;invalid<7U;++invalid)
        {
            decoded=track;
            switch(invalid)
            {
                case 0U: decoded.count=0U; break;
                case 1U: decoded.count=HENKA_SCENE_MAX_WEATHER_KEYS+1U; break;
                case 2U: decoded.ticks_per_second=0U; break;
                case 3U: decoded.ticks_per_second=1000001U; break;
                case 4U: decoded.loop_period=decoded.keys[decoded.count-1U].tick; break;
                case 5U: decoded.keys[decoded.count-1U].state.precipitation.rain=NAN; break;
                case 6U: decoded.keys[decoded.count-1U].tick=0U; break;
                default: break;
            }
            CHECK(henka_weather_player_seek(scene,&decoded,&player,0U)==HENKA_ERROR_INVALID_ARGUMENT);
            CHECK(henka_weather_player_advance(scene,&decoded,&player,UINT64_MAX)==HENKA_ERROR_INVALID_ARGUMENT);
            OK(henka_scene_get_weather(scene,&observed));
            CHECK(player.tick==prior_tick && henka_scene_get_render_revision(scene)==prior_render &&
                scene->content_revision==prior_content && memcmp(&prior,&observed,sizeof(prior))==0);
        }
    }
    track.count=HENKA_SCENE_MAX_WEATHER_KEYS;
    for (size_t i=0U;i<track.count;++i)
    {
        track.keys[i]=(henka_scene_weather_key){0};
        track.keys[i].tick=(uint64_t)i*2U;
    }
    OK(henka_weather_track_encode(&track,bytes,sizeof(bytes),&n));
    CHECK(n==HENKA_WEATHER_TRACK_MAX_BYTES);
    OK(henka_weather_track_decode(bytes,n,&decoded,&scratch));
    OK(henka_weather_track_encode(&decoded,again,sizeof(again),&m));
    CHECK(n==m && memcmp(bytes,again,n)==0);
    edits[0].tick=1; edits[0].key.tick=1;
    edits[1].tick=2; edits[1].erase=true;
    saved=track;
    CHECK(henka_weather_track_edit(&track,&scratch,edits,1)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(&track,&saved,sizeof(track))==0);
    OK(henka_weather_track_edit(&track,&scratch,edits,2));
    CHECK(track.count==HENKA_SCENE_MAX_WEATHER_KEYS && track.keys[1].tick==1);
    edits[0].tick=0; edits[0].erase=true; saved=track;
    CHECK(henka_weather_track_edit(&track,&scratch,edits,1)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&track,&saved,sizeof(track))==0);
    CHECK(test_file()==0);
    result=0;
cleanup:
    if (scene) henka_scene_destroy(scene);
    return result;
}
