#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#include <sys/stat.h>
#include <unistd.h>
#else
#include <direct.h>
#endif
#include "game_authoring.h"
#include <henka/weather_track.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"coordinator weather binding line %d: %s\n",__LINE__,#x);goto cleanup;}} while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_weather_track track;
static unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES];
int main(void)
{
    const char* root="build/test_tmp/weather-binding-coordinator";
    const char* asset="bound.hwtk";
    const char* asset_file="build/test_tmp/weather-binding-coordinator/bound.hwtk";
    const char* scene_file="build/test_tmp/weather-binding-coordinator/weather.hscene";
    const char* manifest_file="build/test_tmp/weather-binding-coordinator/henka.project";
    bool owns_root=false,dirty=false;
    henka_scene *scene=NULL,*cold=NULL,*failed=NULL;
    sandbox3d_game_authoring *authoring=NULL,*opened=NULL,*rejected=NULL;
    henka_scene_environment_desc env=henka_scene_environment_default();
    henka_scene_weather_state state;
    henka_scene_document_weather_binding binding;
    const size_t before=henka_memory_get_allocation_count();
    int result=1;
    OK(henka_path_ensure_parent_directory("build/test_tmp/.marker"));
#if defined(_WIN32)
    CHECK(_mkdir(root)==0);
#else
    CHECK(mkdir(root,0700)==0);
#endif
    owns_root=true;
    track.ticks_per_second=60U;track.count=2U;
    track.keys[0].curve=HENKA_SCENE_WEATHER_LINEAR;
    track.keys[1].tick=120U;track.keys[1].state.precipitation.rain=1.0f;
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(henka_scene_create(&scene));
    env.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL;env.time_of_day_hours=16.0f;
    OK(henka_scene_set_environment(scene,env));
    OK(sandbox3d_game_authoring_create(scene,"weather.hscene",&authoring));
    OK(sandbox3d_game_authoring_bind_weather(authoring,root,asset,60U));
    OK(henka_scene_get_weather(scene,&state));CHECK(state.precipitation.rain==0.5f);
    OK(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty));CHECK(dirty);
    OK(sandbox3d_game_authoring_save(authoring,root));
    OK(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty));CHECK(!dirty);
    sandbox3d_game_authoring_destroy(authoring);authoring=NULL;henka_scene_destroy(scene);scene=NULL;
    OK(sandbox3d_game_authoring_open_project(root,&cold,&opened));
    OK(sandbox3d_game_authoring_get_weather_binding(opened,&binding));
    CHECK(strcmp(binding.relative_path,asset)==0&&binding.initial_tick==60U);
    OK(henka_scene_get_weather(cold,&state));CHECK(state.precipitation.rain==0.5f);
    const uint64_t rev=henka_scene_get_render_revision(cold);
    CHECK(remove(asset_file)==0);
    CHECK(sandbox3d_game_authoring_reload(opened,root)!=HENKA_SUCCESS);
    CHECK(henka_scene_get_render_revision(cold)==rev);
    OK(henka_scene_get_weather(cold,&state));CHECK(state.precipitation.rain==0.5f);
    OK(sandbox3d_game_authoring_get_weather_binding(opened,&binding));CHECK(binding.initial_tick==60U);
    CHECK(sandbox3d_game_authoring_open_project(root,&failed,&rejected)!=HENKA_SUCCESS);
    CHECK(!failed&&!rejected);
    OK(henka_weather_track_save(&track,root,asset,bytes,sizeof(bytes)));
    OK(sandbox3d_game_authoring_reload(opened,root));
    OK(sandbox3d_game_authoring_bind_weather(opened,root,"",0U));
    OK(sandbox3d_game_authoring_save(opened,root));
    CHECK(remove(asset_file)==0);
    OK(sandbox3d_game_authoring_reload(opened,root));
    OK(sandbox3d_game_authoring_get_weather_binding(opened,&binding));CHECK(!binding.relative_path[0]);
    result=0;
cleanup:
    sandbox3d_game_authoring_destroy(rejected); henka_scene_destroy(failed);
    sandbox3d_game_authoring_destroy(opened);henka_scene_destroy(cold);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);
    if(owns_root)
    {
        (void)remove(asset_file);(void)remove(scene_file);(void)remove(manifest_file);
#if defined(_WIN32)
        (void)_rmdir(root);
#else
        (void)rmdir(root);
#endif
    }
    if(henka_memory_get_allocation_count()!=before) return 1;
    if(!result) puts("Actual game-authoring project bind/save/cold reopen/reload rollback/unbind PASS");
    return result;
}
