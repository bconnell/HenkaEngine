#include "editor_weather_track.h"
#include "editor_utility_settings_layout.h"
#include <henka/memory.h>
#include <henka/persistence.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#define CHECK(x) do {if(!(x)){fprintf(stderr,"track editor line %d: %s\n",__LINE__,#x);goto cleanup;}} while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static sandbox3d_editor_weather_track draft,reopened;
static FILE* open_new(const char* path)
{
#if defined(_WIN32)
    FILE* file=NULL;
    return fopen_s(&file,path,"wbx")==0?file:NULL;
#else
    return fopen(path,"wbx");
#endif
}
int main(void)
{
    const char* root="build/test_tmp";
    const char* filename="editor-timeline-native.hwtk";
    const char* path="build/test_tmp/editor-timeline-native.hwtk";
    const size_t before=henka_memory_get_allocation_count();
    henka_scene* scene=NULL,*other=NULL;
    henka_scene_environment_desc env=henka_scene_environment_default(),seen_env;
    henka_scene_weather_state state;
    bool file_owned=false;
    FILE* file=NULL;
    int result=1;
    OK(henka_scene_create(&scene)); OK(henka_scene_create(&other));
    env.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL; env.time_of_day_hours=17.25f;
    OK(henka_scene_set_environment(scene,env));
    const uint64_t initial=henka_scene_get_render_revision(scene);
    OK(sandbox3d_editor_weather_track_new(&draft,scene));
    CHECK(draft.track.count==1U&&draft.dirty&&draft.track.ticks_per_second==60U);
    CHECK(henka_scene_get_render_revision(scene)==initial);
    CHECK(sandbox3d_editor_weather_track_new(&draft,scene)==HENKA_ERROR_INVALID_STATE);
    OK(henka_scene_get_weather(scene,&state));
    state.precipitation.rain=1.0f;
    OK(henka_scene_apply_weather(scene,&state));
    const uint64_t rainy=henka_scene_get_render_revision(scene);
    memcpy(draft.tick,"120",sizeof("120"));
    OK(sandbox3d_editor_weather_track_capture(&draft,scene));
    CHECK(draft.track.count==2U&&draft.track.keys[1].tick==120U);
    CHECK(henka_scene_get_render_revision(scene)==rainy);
    CHECK(sandbox3d_editor_weather_track_capture(&draft,other)==HENKA_ERROR_INVALID_STATE);
    memcpy(draft.tick,"18446744073709551616",sizeof("18446744073709551616"));
    CHECK(sandbox3d_editor_weather_track_seek(&draft,scene)==HENKA_ERROR_INVALID_ARGUMENT);
    memcpy(draft.tick,"60",sizeof("60"));
    CHECK(sandbox3d_editor_weather_track_seek(&draft,other)==HENKA_ERROR_INVALID_STATE);
    OK(sandbox3d_editor_weather_track_seek(&draft,scene));
    CHECK(draft.player.tick==60U&&henka_scene_get_render_revision(scene)==rainy+1U);
    OK(henka_scene_get_weather(scene,&state)); CHECK(state.precipitation.rain==0.5f);
    OK(henka_scene_get_environment(scene,&seen_env)); CHECK(seen_env.time_of_day_hours==17.25f);
    OK(sandbox3d_editor_weather_track_seek(&draft,scene));
    CHECK(henka_scene_get_render_revision(scene)==rainy+1U);
    memcpy(draft.tick,"18446744073709551615",sizeof("18446744073709551615"));
    OK(sandbox3d_editor_weather_track_seek(&draft,scene));
    CHECK(draft.player.tick==120U&&strcmp(draft.tick,"120")==0);
    memcpy(draft.path,filename,strlen(filename)+1U);
    OK(henka_path_ensure_parent_directory(path));
    file=open_new(path); CHECK(file!=NULL); file_owned=true;
    CHECK(fclose(file)==0); file=NULL;
    OK(sandbox3d_editor_weather_track_save(&draft,scene,root));
    CHECK(!draft.dirty);
    memcpy(reopened.path,filename,strlen(filename)+1U);
    const uint64_t prior=henka_scene_get_render_revision(scene);
    OK(sandbox3d_editor_weather_track_load(&reopened,scene,root));
    CHECK(henka_scene_get_render_revision(scene)==prior&&reopened.track.count==2U);
    memcpy(reopened.tick,"30",sizeof("30")); OK(sandbox3d_editor_weather_track_seek(&reopened,scene));
    OK(henka_scene_get_weather(scene,&state)); CHECK(state.precipitation.rain==0.25f);
    memcpy(reopened.path,"../invalid.hwtk",sizeof("../invalid.hwtk"));
    CHECK(sandbox3d_editor_weather_track_load(&reopened,scene,root)!=HENKA_SUCCESS);
    CHECK(reopened.track.count==2U&&reopened.player.tick==30U);
    /* Preview explicitly starts from the typed tick; fractional elapsed
     * time carries to the next frame, pause leaves exact published tick. */
    memcpy(reopened.tick,"0",sizeof("0"));
    OK(sandbox3d_editor_weather_track_play(&reopened,scene)); CHECK(reopened.running);
    OK(sandbox3d_editor_weather_track_update(&reopened,scene,0.125)); CHECK(reopened.player.tick==7U);
    OK(sandbox3d_editor_weather_track_update(&reopened,scene,0.125)); CHECK(reopened.player.tick==15U);
    sandbox3d_editor_weather_track_pause(&reopened);
    OK(sandbox3d_editor_weather_track_update(&reopened,scene,1.0)); CHECK(reopened.player.tick==15U);
    OK(sandbox3d_editor_weather_track_play(&reopened,scene));
    OK(sandbox3d_editor_weather_track_update(&reopened,scene,1.75)); CHECK(reopened.player.tick==120U&&!reopened.running);
    OK(henka_scene_get_weather(scene,&state)); CHECK(state.precipitation.rain==1.0f);
    reopened.track.loop_period=180U;
    memcpy(reopened.tick,"150",sizeof("150"));
    OK(sandbox3d_editor_weather_track_play(&reopened,scene)); CHECK(reopened.running);
    OK(sandbox3d_editor_weather_track_update(&reopened,scene,1.0)); CHECK(reopened.player.tick==30U&&reopened.running);
    OK(henka_scene_get_weather(scene,&state)); CHECK(state.precipitation.rain==0.25f);
    const uint64_t prior_loop=henka_scene_get_render_revision(scene);
    CHECK(sandbox3d_editor_weather_track_update(&reopened,scene,NAN)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(reopened.player.tick==30U&&!reopened.running&&henka_scene_get_render_revision(scene)==prior_loop);
    OK(sandbox3d_editor_weather_track_play(&reopened,scene)); CHECK(reopened.running);
    reopened.track.keys[1].state.precipitation.rain=-1.0f;
    CHECK(sandbox3d_editor_weather_track_update(&reopened,scene,0.125)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(reopened.player.tick==30U&&!reopened.running&&henka_scene_get_render_revision(scene)==prior_loop);
    reopened.track.keys[1].state.precipitation.rain=1.0f;
    reopened.track.loop_period=0;
    memcpy(reopened.tick,"30",sizeof("30"));
    OK(sandbox3d_editor_weather_track_play(&reopened,scene)); CHECK(reopened.running);
    CHECK(sandbox3d_editor_weather_track_update(&reopened,other,0.25)==HENKA_ERROR_INVALID_STATE);
    CHECK(reopened.player.tick==30U&&!reopened.running);
    OK(sandbox3d_editor_weather_track_play(&reopened,scene));
    env.time_of_day_enabled=true; OK(henka_scene_set_environment(scene,env));
    memcpy(reopened.tick,"90",sizeof("90"));
    CHECK(sandbox3d_editor_weather_track_seek(&reopened,scene)==HENKA_ERROR_INVALID_STATE);
    CHECK(sandbox3d_editor_weather_track_update(&reopened,scene,0.25)==HENKA_ERROR_INVALID_STATE);
    CHECK(reopened.player.tick==30U&&!reopened.running);
    env.time_of_day_enabled=false;
    env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT; OK(henka_scene_set_environment(scene,env));
    memcpy(reopened.tick,"90",sizeof("90"));
    CHECK(sandbox3d_editor_weather_track_seek(&reopened,scene)==HENKA_ERROR_INVALID_STATE);
    CHECK(reopened.player.tick==30U);
    reopened.owner=NULL; CHECK(sandbox3d_editor_weather_track_seek(&reopened,scene)==HENKA_ERROR_INVALID_STATE);
    for(size_t i=0;i<2U;++i)
    {
        sandbox3d_utility_settings_layout layout;
        const henka_ui_rect viewport={9.25f,40.0f,i?304.0f:112.0f,160.0f};
        OK(sandbox3d_utility_settings_layout_build_with_track(viewport,false,true,true,0.0f,&layout));
        CHECK(layout.weather_track_toggle.y>layout.weather_precision_cancel.y);
        for(size_t j=0;j<16U;++j)
        {
            const henka_ui_rect row=layout.weather_track_rows[j];
            CHECK(row.width==viewport.width&&row.height==24.0f);
            CHECK(row.y>=layout.weather_track_toggle.y+layout.weather_track_toggle.height);
            if(j) CHECK(row.y>=layout.weather_track_rows[j-1U].y+24.0f);
        }
        CHECK(layout.weather_track_rows[15].y+24.0f<layout.compass_heading.y);
    }
    sandbox3d_editor_weather_track_reset(&reopened);
    CHECK(!reopened.owner&&!reopened.dirty&&!reopened.track.count);
    result=0;
cleanup:
    if(file) (void)fclose(file);
    if(file_owned) (void)remove(path);
    henka_scene_destroy(other); henka_scene_destroy(scene);
    if(henka_memory_get_allocation_count()!=before) return 1;
    if(!result) puts("Native HWTK authoring, preview play/pause, fractional carry, loop seam, rollback and layout PASS");
    return result;
}
