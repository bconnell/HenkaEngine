#include "editor_weather_track.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool owns(const sandbox3d_editor_weather_track* draft,const henka_scene* scene)
{
    return draft&&scene&&draft->owner==scene&&draft->track.count>0U;
}

static bool read_tick(const char text[21],uint64_t* out)
{
    uint64_t value=0U;
    if(!text[0]||!memchr(text,0,21U)) return false;
    for(size_t i=0;text[i];++i)
    {
        if(text[i]<'0'||text[i]>'9') return false;
        const unsigned int digit=(unsigned int)(text[i]-'0');
        if(value>(UINT64_MAX-digit)/10U) return false;
        value=value*10U+digit;
    }
    *out=value;
    return true;
}

static bool valid_path(const sandbox3d_editor_weather_track* draft)
{
    if(!memchr(draft->path,0,sizeof(draft->path))) return false;
    const size_t n=strlen(draft->path);
    return n>5U&&strcmp(draft->path+n-5U,".hwtk")==0;
}

void sandbox3d_editor_weather_track_reset(sandbox3d_editor_weather_track* draft)
{
    if(draft) memset(draft,0,sizeof(*draft));
}

henka_result sandbox3d_editor_weather_track_new(sandbox3d_editor_weather_track* draft,const henka_scene* scene)
{
    henka_scene_weather_key key={0};
    if(!draft||!scene) return HENKA_ERROR_INVALID_ARGUMENT;
    if(draft->dirty) return HENKA_ERROR_INVALID_STATE;
    henka_result r=henka_scene_get_weather(scene,&key.state);
    if(r!=HENKA_SUCCESS) return r;
    key.curve=HENKA_SCENE_WEATHER_LINEAR;
    memset(&draft->scratch,0,sizeof(draft->scratch));
    draft->scratch.ticks_per_second=60U;
    draft->scratch.count=1U;
    draft->scratch.keys[0]=key;
    r=henka_weather_track_validate(&draft->scratch);
    if(r!=HENKA_SUCCESS) return r;
    sandbox3d_editor_weather_track_pause(draft);
    draft->track=draft->scratch;
    draft->owner=scene;
    draft->player.tick=0U;
    draft->dirty=true;
    memcpy(draft->tick,"0",2U);
    return HENKA_SUCCESS;
}

henka_result sandbox3d_editor_weather_track_load(sandbox3d_editor_weather_track* draft,const henka_scene* scene,const char* root)
{
    if(!draft||!scene||!valid_path(draft)) return HENKA_ERROR_INVALID_ARGUMENT;
    if(draft->dirty) return HENKA_ERROR_INVALID_STATE;
    henka_result r=henka_weather_track_load(root,draft->path,draft->bytes,sizeof(draft->bytes),&draft->track,&draft->scratch);
    if(r==HENKA_SUCCESS)
    {
        sandbox3d_editor_weather_track_pause(draft);
        draft->owner=scene;
        draft->player.tick=0U;
        memcpy(draft->tick,"0",2U);
    }
    return r;
}

henka_result sandbox3d_editor_weather_track_save(sandbox3d_editor_weather_track* draft,const henka_scene* scene,const char* root)
{
    if(!draft||!scene||!draft->track.count||(draft->owner&&draft->owner!=scene)) return HENKA_ERROR_INVALID_STATE;
    if(!valid_path(draft)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_weather_track_save(&draft->track,root,draft->path,draft->bytes,sizeof(draft->bytes));
    if(r==HENKA_SUCCESS) draft->dirty=false;
    return r;
}

henka_result sandbox3d_editor_weather_track_capture(sandbox3d_editor_weather_track* draft,const henka_scene* scene)
{
    henka_weather_edit edit={0};
    if(!owns(draft,scene)) return HENKA_ERROR_INVALID_STATE;
    if(!read_tick(draft->tick,&edit.tick)) return HENKA_ERROR_INVALID_ARGUMENT;
    edit.key.tick=edit.tick;
    edit.key.curve=HENKA_SCENE_WEATHER_LINEAR;
    for(size_t i=0;i<draft->track.count;++i)
        if(draft->track.keys[i].tick==edit.tick) edit.key.curve=draft->track.keys[i].curve;
    henka_result r=henka_scene_get_weather(scene,&edit.key.state);
    if(r!=HENKA_SUCCESS) return r;
    r=henka_weather_track_edit(&draft->track,&draft->scratch,&edit,1U);
    if(r==HENKA_SUCCESS)
    {
        sandbox3d_editor_weather_track_pause(draft);
        draft->dirty=true;
    }
    return r;
}

henka_result sandbox3d_editor_weather_track_seek(sandbox3d_editor_weather_track* draft,henka_scene* scene)
{
    uint64_t tick;
    henka_scene_environment_desc environment;
    if(!owns(draft,scene)) return HENKA_ERROR_INVALID_STATE;
    if(!read_tick(draft->tick,&tick)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_scene_get_environment(scene,&environment);
    if(r!=HENKA_SUCCESS) return r;
    /* The existing solar cycle also integrates cloud phase. Do not pretend
     * an exact manual weather sample can own that competing clock. */
    if(environment.time_of_day_enabled) return HENKA_ERROR_INVALID_STATE;
    r=henka_weather_player_seek(scene,&draft->track,&draft->player,tick);
    if(r==HENKA_SUCCESS)
    {
        sandbox3d_editor_weather_track_pause(draft);
        (void)snprintf(draft->tick,sizeof(draft->tick),"%" PRIu64,draft->player.tick);
    }
    return r;
}

void sandbox3d_editor_weather_track_pause(sandbox3d_editor_weather_track* draft)
{
    if(draft)
    {
        draft->running=false;
        draft->remainder_ticks=0.0;
    }
}
henka_result sandbox3d_editor_weather_track_play(sandbox3d_editor_weather_track* draft,henka_scene* scene)
{
    henka_result r=sandbox3d_editor_weather_track_seek(draft,scene);
    if(r==HENKA_SUCCESS)
        draft->running=draft->track.loop_period!=0U||
            draft->player.tick<draft->track.keys[draft->track.count-1U].tick;
    return r;
}
henka_result sandbox3d_editor_weather_track_update(sandbox3d_editor_weather_track* draft,henka_scene* scene,double delta_seconds)
{
    if(!draft) return HENKA_ERROR_INVALID_ARGUMENT;
    if(!draft->running) return HENKA_SUCCESS;
    henka_scene_environment_desc environment;
    if(!owns(draft,scene)||henka_scene_get_environment(scene,&environment)!=HENKA_SUCCESS||
        environment.mode!=HENKA_SCENE_ENVIRONMENT_PROCEDURAL||environment.time_of_day_enabled)
    {
        sandbox3d_editor_weather_track_pause(draft);
        return HENKA_ERROR_INVALID_STATE;
    }
    /* The scene environment delta uses this same documented bound. At the
     * HWTK maximum rate, floor(total) remains far below UINT64_MAX. */
    if(!isfinite(delta_seconds)||delta_seconds<0.0||delta_seconds>86400.0||
        draft->track.ticks_per_second==0U||draft->track.ticks_per_second>1000000U||
        !isfinite(draft->remainder_ticks)||draft->remainder_ticks<0.0||draft->remainder_ticks>=1.0||
        draft->track.count>HENKA_SCENE_MAX_WEATHER_KEYS)
    {
        sandbox3d_editor_weather_track_pause(draft);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    const double total=delta_seconds*(double)draft->track.ticks_per_second+draft->remainder_ticks;
    const uint64_t ticks=(uint64_t)floor(total);
    if(ticks==0U)
    {
        draft->remainder_ticks=total;
        return HENKA_SUCCESS;
    }
    const henka_result r=henka_weather_player_advance(scene,&draft->track,&draft->player,ticks);
    if(r!=HENKA_SUCCESS)
    {
        sandbox3d_editor_weather_track_pause(draft);
        return r;
    }
    draft->remainder_ticks=total-(double)ticks;
    (void)snprintf(draft->tick,sizeof(draft->tick),"%" PRIu64,draft->player.tick);
    if(!draft->track.loop_period&&draft->player.tick==draft->track.keys[draft->track.count-1U].tick)
        sandbox3d_editor_weather_track_pause(draft);
    return HENKA_SUCCESS;
}
