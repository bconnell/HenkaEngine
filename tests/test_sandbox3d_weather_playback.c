#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#include <sys/stat.h>
#include <unistd.h>
#else
#include <direct.h>
#include <process.h>
#endif
#include "game_authoring.h"
#include <henka/weather_track.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <henka/engine.h>
#include "henka_internal.h"
#include "../engine/src/scene/scene_internal.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"runtime weather line %d: %s\n",__LINE__,#x);goto cleanup;}} while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_weather_track track,loaded;
static unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES],initial_bytes[HENKA_WEATHER_TRACK_MAX_BYTES];
static bool check_view(const sandbox3d_game_authoring* authoring,uint64_t tick,uint32_t fraction)
{
    sandbox3d_play_weather_view view;
    return sandbox3d_game_authoring_get_play_weather(authoring,&view)==HENKA_SUCCESS&&
        view.bound&&view.tick==tick&&view.sub_tick_numerator==fraction&&view.ticks_per_second==track.ticks_per_second;
}
static bool rain_matches(henka_scene* scene,uint64_t tick)
{
    henka_scene_weather_state expected,actual;
    return henka_scene_weather_sample(track.keys,track.count,track.loop_period,tick,&expected)==HENKA_SUCCESS&&
        henka_scene_get_weather(scene,&actual)==HENKA_SUCCESS&&
        actual.precipitation.rain==expected.precipitation.rain&&
        actual.precipitation.rain_offset.x==expected.precipitation.rain_offset.x&&
        actual.precipitation.snow==expected.precipitation.snow&&
        actual.aerial_perspective_density==expected.aerial_perspective_density;
}
static FILE* capture_open(const char* path)
{
#if defined(_WIN32)
    FILE* f=NULL;
    return fopen_s(&f,path,"rb")==0?f:NULL;
#else
    return fopen(path,"rb");
#endif
}
static henka_result capture_weather_frame(henka_engine* engine,henka_scene* scene,const char* path)
{
    for(size_t i=0;i<5U;++i)
    {
        henka_result r=i==4U?henka_engine_request_frame_capture(engine,path):HENKA_SUCCESS;
        if(r==HENKA_SUCCESS) r=henka_renderer_begin_frame(engine->renderer);
        if(r!=HENKA_SUCCESS) return r;
        henka_renderer_clear_frame(engine->renderer);
        r=henka_renderer_draw_scene(engine->renderer,scene);
        const henka_result end=henka_renderer_end_frame(engine->renderer);
        if(r!=HENKA_SUCCESS) return r;
        if(end!=HENKA_SUCCESS) return end;
    }
    return HENKA_SUCCESS;
}
static bool compare_images(const char* a,const char* b,size_t* raw,size_t* visible)
{
    FILE* x=capture_open(a);
    FILE* y=capture_open(b);
    bool ok=false;
    if(x&&y)
    {
        unsigned char hx[54],hy[54];
        if(fread(hx,1U,sizeof(hx),x)==sizeof(hx)&&fread(hy,1U,sizeof(hy),y)==sizeof(hy)&&
            memcmp(hx,hy,sizeof(hx))==0)
        {
            int cx,cy;size_t n=0U;*raw=0U;*visible=0U;
            while((cx=fgetc(x))!=EOF&&(cy=fgetc(y))!=EOF)
            {
                const int delta=cx>cy?cx-cy:cy-cx;
                if(delta>0)++*raw;
                if(delta>1)++*visible;
                ++n;
            }
            ok=n==320U*240U*3U&&fgetc(y)==EOF&&!ferror(x)&&!ferror(y);
        }
    }
    if(x&&fclose(x)!=0)ok=false;
    if(y&&fclose(y)!=0)ok=false;
    return ok;
}
static int render_witness(int argc,char** argv)
{
    char owned[128];
    const char* asset_base=argc==4?argv[2]:".";
    const char* root=argc==4?argv[3]:owned;
    if(argc!=4)
    {
#if defined(_WIN32)
        const unsigned long process=(unsigned long)_getpid();
#else
        const unsigned long process=(unsigned long)getpid();
#endif
        const int n=snprintf(owned,sizeof(owned),"weather-playback-render-%lu",process);
        if(n<=0||(size_t)n>=sizeof(owned)) return 1;
#if defined(_WIN32)
        if(_mkdir(owned)!=0)return 1;
#else
        if(mkdir(owned,0700)!=0)return 1;
#endif
    }
    char dry[4096],wet[4096],paused[4096],resumed_image[4096],file[4096];
    const int d=snprintf(dry,sizeof(dry),"%s/dry.bmp",root);
    const int w=snprintf(wet,sizeof(wet),"%s/wet.bmp",root);
    const int p=snprintf(paused,sizeof(paused),"%s/paused.bmp",root);
    const int q=snprintf(resumed_image,sizeof(resumed_image),"%s/resumed.bmp",root);
    if(q<=0||(size_t)q>=sizeof(resumed_image)||d<=0||w<=0||p<=0||(size_t)d>=sizeof(dry)||(size_t)w>=sizeof(wet)||(size_t)p>=sizeof(paused))return 1;
    const size_t before=henka_memory_get_allocation_count();
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    sandbox3d_game_authoring* authoring=NULL;
    int result=1;
    henka_engine_config config={0};
    config.application_name="Native bound weather playback render witness";
    config.asset_base_path=asset_base;config.user_data_base_path=root;
    config.window_width=320;config.window_height=240;config.window_start_hidden=true;
    OK(henka_engine_create(&config,&engine));OK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED));
    OK(henka_scene_create(&scene));
    henka_camera camera=henka_camera_create_perspective(1.04f,4.0f/3.0f,.1f,100.0f);
    camera.position=(henka_vec3){0,1,0};CHECK(henka_camera_look_at(&camera,(henka_vec3){0,1,-1}));
    OK(henka_scene_set_camera(scene,&camera));
    OK(henka_scene_set_environment_preset(scene,HENKA_SCENE_ENVIRONMENT_PRESET_CLEAR_MIDDAY));
    track.ticks_per_second=60U;track.count=2U;track.keys[0].curve=HENKA_SCENE_WEATHER_LINEAR;
    track.keys[1].tick=60U;track.keys[1].state.precipitation.rain=1.0f;
    track.keys[1].state.precipitation.rain_offset.x=5.0f;
    track.keys[1].state.precipitation.rain_offset.y=3.0f;
    OK(henka_weather_track_save(&track,root,"render.hwtk",bytes,sizeof(bytes)));
    OK(sandbox3d_game_authoring_create(scene,"render.hscene",&authoring));
    OK(sandbox3d_game_authoring_bind_weather(authoring,root,"render.hwtk",0U));
    OK(sandbox3d_game_authoring_save(authoring,root));
    OK(sandbox3d_game_authoring_start_play(authoring));
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(authoring);
    CHECK(play&&rain_matches(play,0U));
    const uint64_t dry_rev=henka_scene_get_render_revision(play);
    OK(capture_weather_frame(engine,play,dry));
    CHECK(henka_scene_get_render_revision(play)==dry_rev);
    for(size_t i=0;i<60U;++i)OK(sandbox3d_game_authoring_tick_play(authoring));
    OK(sandbox3d_game_authoring_pause_play(authoring));
    CHECK(check_view(authoring,60U,0U)&&rain_matches(play,60U));
    const uint64_t wet_rev=henka_scene_get_render_revision(play);
    CHECK(wet_rev>dry_rev);
    OK(capture_weather_frame(engine,play,wet));OK(capture_weather_frame(engine,play,paused));
    CHECK(henka_scene_get_render_revision(play)==wet_rev&&check_view(authoring,60U,0U));
    size_t changed,visible,pause_changed,pause_visible;
    CHECK(compare_images(dry,wet,&changed,&visible)&&compare_images(wet,paused,&pause_changed,&pause_visible));
    printf("Native HWTK Play renderer dry/wet revisions %llu->%llu, changed channels=%zu visible (>1)=%zu, paused exact differences=%zu\n",
        (unsigned long long)dry_rev,(unsigned long long)wet_rev,changed,visible,pause_changed);
    CHECK(visible>100U&&pause_changed==0U);
    OK(sandbox3d_game_authoring_stop_play(authoring));CHECK(rain_matches(scene,0U));
    OK(sandbox3d_game_authoring_save_restart_checkpoint(authoring,root,"weather","render-test","render.hscene"));
    sandbox3d_game_authoring_destroy(authoring);authoring=NULL;henka_scene_destroy(scene);scene=NULL;
    OK(sandbox3d_game_authoring_open_project(root,&scene,&authoring));
    bool present=false;
    OK(sandbox3d_game_authoring_load_restart_checkpoint(authoring,root,"weather","render-test","render.hscene",&present));
    CHECK(present);OK(sandbox3d_game_authoring_start_play(authoring));OK(sandbox3d_game_authoring_pause_play(authoring));
    play=sandbox3d_game_authoring_get_play_scene(authoring);
    CHECK(check_view(authoring,60U,0U)&&rain_matches(play,60U)&&rain_matches(scene,0U));
    OK(capture_weather_frame(engine,play,resumed_image));
    size_t resumed_changed,resumed_visible;
    CHECK(compare_images(wet,resumed_image,&resumed_changed,&resumed_visible));
    printf("Native HWTK cold restart wet/resumed channels differing=%zu, visible (>1)=%zu\n",resumed_changed,resumed_visible);
    CHECK(resumed_visible==0U);
    OK(sandbox3d_game_authoring_stop_play(authoring));

    result=0;
cleanup:
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);henka_engine_destroy(engine);
    if(henka_memory_get_allocation_count()!=before) result=1;
    if(argc!=4&&result==0)
    {
        static const char* names[]={"dry.bmp","wet.bmp","paused.bmp","resumed.bmp","render.hwtk","render.hscene","henka.project","saves/weather.save"};
        for(size_t i=0;i<sizeof(names)/sizeof(names[0]);++i)
        {
            const int n=snprintf(file,sizeof(file),"%s/%s",root,names[i]);
            if(n<=0||(size_t)n>=sizeof(file)||remove(file)!=0)result=1;
        }
#if defined(_WIN32)
        (void)snprintf(file,sizeof(file),"%s/saves",root);
        if(_rmdir(file)!=0||_rmdir(root)!=0)result=1;
#else
        (void)snprintf(file,sizeof(file),"%s/saves",root);
        if(rmdir(file)!=0||rmdir(root)!=0)result=1;
#endif
    }
    return result;
}
int main(int argc,char** argv)
{
    if(argc>1&&strcmp(argv[1],"--render")==0) return render_witness(argc,argv);

    const char* root="build/test_tmp/weather-playback-project";
    const char* asset="bound.hwtk";
    const char* asset_file="build/test_tmp/weather-playback-project/bound.hwtk";
    const char* scene_file="build/test_tmp/weather-playback-project/weather.hscene";
    const char* manifest_file="build/test_tmp/weather-playback-project/henka.project";
    bool owned=false,dirty=false;
    const size_t before=henka_memory_get_allocation_count();
    henka_scene *scene=NULL,*play=NULL;
    sandbox3d_game_authoring *authoring=NULL;
    henka_scene_environment_desc env=henka_scene_environment_default();
    henka_scene_document* document=NULL;
    henka_scene_document_weather_binding binding;
    size_t initial_size=0U,loaded_size=0U;
    uint64_t initial_revision;
    int result=1;
    OK(henka_path_ensure_parent_directory("build/test_tmp/.marker"));
#if defined(_WIN32)
    CHECK(_mkdir(root)==0);
#else
    CHECK(mkdir(root,0700)==0);
#endif
    owned=true;
    track.ticks_per_second=100U;track.count=3U;
    track.keys[0].curve=HENKA_SCENE_WEATHER_HOLD;
    track.keys[1].tick=10U;track.keys[1].curve=HENKA_SCENE_WEATHER_LINEAR;
    track.keys[2].tick=110U;track.keys[2].state.precipitation.rain=1.0f;
    track.keys[2].state.precipitation.rain_offset.x=20.0f;
    track.keys[2].state.precipitation.snow=0.25f;
    track.keys[2].state.aerial_perspective_density=0.02f;
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(henka_weather_track_encode(&track,initial_bytes,sizeof(initial_bytes),&initial_size));
    OK(henka_scene_create(&scene));
    env.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL;env.time_of_day_hours=16.0f;
    OK(henka_scene_set_environment(scene,env));
    OK(sandbox3d_game_authoring_create(scene,"weather.hscene",&authoring));
    OK(sandbox3d_game_authoring_bind_weather(authoring,root,asset,10U));
    OK(sandbox3d_game_authoring_save(authoring,root));
    initial_revision=henka_scene_get_render_revision(scene);
    OK(sandbox3d_game_authoring_start_play(authoring));
    play=sandbox3d_game_authoring_get_play_scene(authoring);
    CHECK(play&&play!=scene&&check_view(authoring,10U,0U)&&rain_matches(play,10U));
    const uint64_t r0=henka_scene_get_render_revision(play);
    OK(sandbox3d_game_authoring_tick_play(authoring));CHECK(check_view(authoring,11U,40U)&&rain_matches(play,11U));
    OK(sandbox3d_game_authoring_tick_play(authoring));CHECK(check_view(authoring,13U,20U)&&rain_matches(play,13U));
    OK(sandbox3d_game_authoring_tick_play(authoring));CHECK(check_view(authoring,15U,0U)&&rain_matches(play,15U));
    CHECK(henka_scene_get_render_revision(play)>r0&&henka_scene_get_render_revision(scene)==initial_revision);
    OK(sandbox3d_game_authoring_pause_play(authoring));
    const uint64_t paused_rev=henka_scene_get_render_revision(play);
    CHECK(sandbox3d_game_authoring_tick_play(authoring)!=HENKA_SUCCESS);
    CHECK(check_view(authoring,15U,0U)&&henka_scene_get_render_revision(play)==paused_rev);
    OK(sandbox3d_game_authoring_step_play(authoring));
    CHECK(check_view(authoring,16U,40U)&&rain_matches(play,16U));
    CHECK(sandbox3d_game_authoring_get_play_state(authoring)==SANDBOX3D_PLAY_SESSION_PAUSED);
    OK(sandbox3d_game_authoring_resume_play(authoring));
    /* Resident snapshot continues after dependency removal, with no write or
     * implicit reload. The next activation rejects the absent dependency. */
    CHECK(remove(asset_file)==0);
    OK(sandbox3d_game_authoring_tick_play(authoring));CHECK(check_view(authoring,18U,20U)&&rain_matches(play,18U));
    for(size_t i=0;i<100U;++i) OK(sandbox3d_game_authoring_tick_play(authoring));
    CHECK(check_view(authoring,110U,0U)&&rain_matches(play,110U));
    const uint64_t endpoint_rev=henka_scene_get_render_revision(play);
    OK(sandbox3d_game_authoring_tick_play(authoring));
    CHECK(check_view(authoring,110U,0U)&&henka_scene_get_render_revision(play)==endpoint_rev);
    OK(sandbox3d_game_authoring_stop_play(authoring));
    CHECK(!sandbox3d_game_authoring_get_play_scene(authoring)&&rain_matches(scene,10U)&&henka_scene_get_render_revision(scene)==initial_revision);
    CHECK(sandbox3d_game_authoring_start_play(authoring)!=HENKA_SUCCESS);
    CHECK(!sandbox3d_game_authoring_get_play_scene(authoring)&&henka_scene_get_render_revision(scene)==initial_revision);
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(sandbox3d_game_authoring_start_play(authoring));
    play=sandbox3d_game_authoring_get_play_scene(authoring);
    CHECK(check_view(authoring,10U,0U));
    /* A canonical publication failure must not advance cursor/remainder or
     * change weather. The whole Play clone is discarded on Stop. */
    const uint64_t previous_revision=play->render_revision;
    play->render_revision=UINT64_MAX;
    CHECK(sandbox3d_game_authoring_tick_play(authoring)==HENKA_ERROR_LIMIT);
    CHECK(check_view(authoring,10U,0U)&&rain_matches(play,10U));
    CHECK(sandbox3d_game_authoring_get_play_state(authoring)==SANDBOX3D_PLAY_SESSION_PAUSED_ERROR);
    play->render_revision=previous_revision;
    OK(sandbox3d_game_authoring_stop_play(authoring));
    CHECK(rain_matches(scene,10U)&&henka_scene_get_render_revision(scene)==initial_revision);
    OK(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty));CHECK(!dirty);
    OK(sandbox3d_game_authoring_save(authoring,root));
    OK(henka_scene_document_create(&document));
    OK(henka_scene_document_load_file(document,root,"weather.hscene"));
    OK(henka_scene_document_get_weather_binding(document,&binding));CHECK(binding.initial_tick==10U);
    OK(henka_scene_document_load_bound_weather_track(document,root,&loaded));
    OK(henka_weather_track_encode(&loaded,bytes,sizeof(bytes),&loaded_size));
    CHECK(loaded_size==initial_size&&memcmp(bytes,initial_bytes,initial_size)==0);
    CHECK(remove(asset_file)==0);
    CHECK(henka_scene_document_load_bound_weather_track(document,root,&loaded)!=HENKA_SUCCESS);
    OK(henka_weather_track_encode(&loaded,bytes,sizeof(bytes),&loaded_size));
    CHECK(loaded_size==initial_size&&memcmp(bytes,initial_bytes,initial_size)==0);
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    sandbox3d_game_authoring_destroy(authoring);authoring=NULL;henka_scene_destroy(scene);scene=NULL;
    OK(sandbox3d_game_authoring_open_project(root,&scene,&authoring));
    OK(sandbox3d_game_authoring_start_play(authoring));CHECK(check_view(authoring,10U,0U));
    OK(sandbox3d_game_authoring_stop_play(authoring));
    /* Cold restart must preserve the actual successful session cursor. */
    OK(sandbox3d_game_authoring_start_play(authoring));
    OK(sandbox3d_game_authoring_tick_play(authoring));CHECK(check_view(authoring,11U,40U));
    OK(sandbox3d_game_authoring_stop_play(authoring));
    OK(sandbox3d_game_authoring_save_restart_checkpoint(authoring,root,"weather","weather-test","weather.hscene"));
    sandbox3d_game_authoring_destroy(authoring);authoring=NULL;
    henka_scene_destroy(scene);scene=NULL;
    OK(sandbox3d_game_authoring_open_project(root,&scene,&authoring));
    bool present=false;
    OK(sandbox3d_game_authoring_load_restart_checkpoint(authoring,root,"weather","weather-test","weather.hscene",&present));
    CHECK(present);
    OK(sandbox3d_game_authoring_start_play(authoring));
    sandbox3d_play_weather_view resumed;
    OK(sandbox3d_game_authoring_get_play_weather(authoring,&resumed));
    printf("Native cold checkpoint resumed tick=%llu remainder=%u expected tick=11 remainder=40\n",
        (unsigned long long)resumed.tick,resumed.sub_tick_numerator);
    CHECK(check_view(authoring,11U,40U)&&rain_matches(sandbox3d_game_authoring_get_play_scene(authoring),11U));
    OK(sandbox3d_game_authoring_tick_play(authoring));
    CHECK(check_view(authoring,13U,20U));
    OK(sandbox3d_game_authoring_stop_play(authoring));
    OK(sandbox3d_game_authoring_save_restart_checkpoint(authoring,root,"weather","weather-test","weather.hscene"));
    sandbox3d_game_authoring_destroy(authoring);authoring=NULL;
    henka_scene_destroy(scene);scene=NULL;
    /* A changed future key keeps the authored initial sample valid. Its
     * identity nevertheless differs and must reject restoring the slot. */
    track.keys[2].state.precipitation.rain=0.5f;
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(sandbox3d_game_authoring_open_project(root,&scene,&authoring));
    present=true;
    CHECK(sandbox3d_game_authoring_load_restart_checkpoint(authoring,root,"weather","weather-test","weather.hscene",&present)!=HENKA_SUCCESS&&!present);
    CHECK(rain_matches(scene,10U));
    track.keys[2].state.precipitation.rain=1.0f;
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(sandbox3d_game_authoring_load_restart_checkpoint(authoring,root,"weather","weather-test","weather.hscene",&present));
    CHECK(present);
    OK(sandbox3d_game_authoring_start_play(authoring));
    CHECK(check_view(authoring,13U,20U));
    OK(sandbox3d_game_authoring_stop_play(authoring));
    /* Fresh authored session is not the restored gameplay session. */
    sandbox3d_game_authoring_destroy(authoring);authoring=NULL;
    henka_scene_destroy(scene);scene=NULL;
    OK(sandbox3d_game_authoring_open_project(root,&scene,&authoring));
    /* Loop seam and rational fractions remain canonical across wrap. */
    track.loop_period=120U;
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(sandbox3d_game_authoring_bind_weather(authoring,root,asset,119U));
    OK(sandbox3d_game_authoring_start_play(authoring));
    play=sandbox3d_game_authoring_get_play_scene(authoring);
    CHECK(check_view(authoring,119U,0U)&&rain_matches(play,119U));
    OK(sandbox3d_game_authoring_tick_play(authoring));CHECK(check_view(authoring,0U,40U)&&rain_matches(play,0U));
    OK(sandbox3d_game_authoring_tick_play(authoring));CHECK(check_view(authoring,2U,20U)&&rain_matches(play,2U));
    OK(sandbox3d_game_authoring_stop_play(authoring));
    /* Low-rate assets must retain sub-ticks without arbitrary rounding. */
    track.ticks_per_second=1U;track.loop_period=0U;
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(sandbox3d_game_authoring_bind_weather(authoring,root,asset,10U));
    OK(sandbox3d_game_authoring_start_play(authoring));
    play=sandbox3d_game_authoring_get_play_scene(authoring);
    const uint64_t low_rev=henka_scene_get_render_revision(play);
    for(size_t i=0;i<59U;++i) OK(sandbox3d_game_authoring_tick_play(authoring));
    CHECK(check_view(authoring,10U,59U)&&henka_scene_get_render_revision(play)==low_rev);
    OK(sandbox3d_game_authoring_tick_play(authoring));CHECK(check_view(authoring,11U,0U)&&rain_matches(play,11U)&&henka_scene_get_render_revision(play)>low_rev);
    /* Competing clock cannot consume a session tick. */
    OK(henka_scene_get_environment(play,&env));env.time_of_day_enabled=true;
    OK(henka_scene_set_environment(play,env));
    CHECK(sandbox3d_game_authoring_tick_play(authoring)==HENKA_ERROR_INVALID_STATE);
    CHECK(check_view(authoring,11U,0U)&&rain_matches(play,11U));
    OK(sandbox3d_game_authoring_stop_play(authoring));
    /* Maximum admitted asset rate and a loop near UINT64_MAX: no overflow,
     * no rounding to the render frame rate. */
    track.ticks_per_second=1000000U;track.loop_period=UINT64_MAX;
    track.keys[2].tick=UINT64_MAX-2U;
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(sandbox3d_game_authoring_bind_weather(authoring,root,asset,UINT64_MAX-3U));
    OK(sandbox3d_game_authoring_start_play(authoring));play=sandbox3d_game_authoring_get_play_scene(authoring);
    CHECK(check_view(authoring,UINT64_MAX-3U,0U));
    OK(sandbox3d_game_authoring_tick_play(authoring));
    CHECK(check_view(authoring,16663U,40U)&&rain_matches(play,16663U));
    OK(sandbox3d_game_authoring_stop_play(authoring));
    result=0;
cleanup:
    henka_scene_document_destroy(document);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);
    if(owned)
    {
        (void)remove("build/test_tmp/weather-playback-project/saves/weather.save");
#if defined(_WIN32)
        (void)_rmdir("build/test_tmp/weather-playback-project/saves");
#else
        (void)rmdir("build/test_tmp/weather-playback-project/saves");
#endif
        (void)remove(asset_file);(void)remove(scene_file);(void)remove(manifest_file);
#if defined(_WIN32)
        (void)_rmdir(root);
#else
        (void)rmdir(root);
#endif
    }
    if(henka_memory_get_allocation_count()!=before) return 1;
    if(!result) puts("Native bound HWTK Play/Pause/Step/Stop, 100Hz/1Hz/1MHz exact fractional ticks, near-max looping/clamp, visual revisions, failure rollback and authored cold reopen PASS");
    return result;
}
