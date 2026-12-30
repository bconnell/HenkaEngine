#include "project_screen_runtime.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

struct sandbox3d_screen_entry
{
    henka_scene_document_id id;
    henka_scene* scene;
    henka_entity entity;
    henka_material original;
    char* original_name;
    henka_video_clip* clip;
    henka_video_player* player;
    henka_audio_system* mixer;
    henka_audio_stream* stream;
    henka_audio_voice_id voice;
    uint32_t sample_rate;
    uint32_t last_reported_frame;
    bool newly_started,looping;
    double fractional_us;
};

static void retire_entry(sandbox3d_screen_entry* e)
{
    if(e->voice)(void)henka_audio_voice_stop(e->mixer,e->voice);
    henka_audio_stream_destroy(e->stream);
    henka_video_player_destroy(e->player);
    henka_video_close(e->clip);
    henka_free(e->original_name);
    *e=(sandbox3d_screen_entry){0};
}

void sandbox3d_screen_retire(sandbox3d_screen_runtime* runtime)
{
    if(!runtime)return;
    for(size_t i=0;i<runtime->count;++i)retire_entry(&runtime->entries[i]);
    henka_free(runtime->entries);*runtime=(sandbox3d_screen_runtime){0};
}

static henka_result restore_screen_at(sandbox3d_screen_runtime* runtime,size_t i)
{
    sandbox3d_screen_entry* e=&runtime->entries[i];
    /* Entity deletion has already retired material references. Otherwise,
     * restore first and keep resources live if publication cannot complete. */
    if(henka_scene_is_entity_valid(e->scene,e->entity))
    {
        const henka_result result=henka_scene_set_entity_material(e->scene,e->entity,e->original);
        if(result!=HENKA_SUCCESS)return result;
    }
    retire_entry(e);
    if(i+1U<runtime->count)*e=runtime->entries[runtime->count-1U];
    --runtime->count;
    if(!runtime->count){henka_free(runtime->entries);runtime->entries=NULL;}
    return HENKA_SUCCESS;
}

static bool frame_time(size_t frame,uint32_t rate,uint64_t* out)
{
    if(!rate||frame/rate>UINT64_MAX/UINT64_C(1000000))return false;
    const uint64_t coarse=(uint64_t)(frame/rate)*UINT64_C(1000000);
    const uint64_t fine=(uint64_t)(frame%rate)*UINT64_C(1000000)/rate;
    if(coarse>UINT64_MAX-fine)return false;
    *out=coarse+fine;return true;
}

henka_result sandbox3d_screen_toggle(sandbox3d_screen_runtime* runtime,henka_engine* engine,
    henka_scene* scene,henka_audio_system* mixer,const char* root,
    const sandbox3d_screen_binding* binding,henka_entity entity,bool* out_on)
{
    if(out_on)*out_on=false;
    if(!runtime||!engine||!scene||!root||!binding||!binding->screen||!out_on||
        !henka_scene_is_entity_valid(scene,entity))return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<runtime->count;++i)
    {
        sandbox3d_screen_entry* e=&runtime->entries[i];
        if(e->id!=binding->screen)continue;
        if(e->scene!=scene||e->entity!=entity)return HENKA_ERROR_INVALID_STATE;
        const henka_result restored=restore_screen_at(runtime,i);
        if(restored!=HENKA_SUCCESS)*out_on=true;
        return restored;
    }
    if(runtime->count>=SIZE_MAX/sizeof(*runtime->entries))return HENKA_ERROR_LIMIT;
    sandbox3d_screen_entry* entries=henka_realloc(runtime->entries,(runtime->count+1U)*sizeof(*entries));
    if(!entries)return HENKA_ERROR_OUT_OF_MEMORY;
    runtime->entries=entries;
    sandbox3d_screen_entry candidate={0};
    candidate.id=binding->screen;candidate.scene=scene;candidate.entity=entity;
    candidate.mixer=mixer;candidate.looping=binding->looping;
    candidate.newly_started=true;candidate.last_reported_frame=UINT32_MAX;
    const henka_material_asset* asset=NULL;
    henka_result result=henka_scene_get_entity_material_asset(scene,entity,&asset);
    if(result==HENKA_SUCCESS&&asset)result=HENKA_ERROR_INVALID_ARGUMENT;
    if(result==HENKA_SUCCESS)result=henka_scene_get_entity_material(scene,entity,&candidate.original);
    if(result==HENKA_SUCCESS&&candidate.original.name)
    {
        const size_t len=strlen(candidate.original.name)+1U;
        candidate.original_name=henka_malloc(len);
        if(!candidate.original_name)result=HENKA_ERROR_OUT_OF_MEMORY;
        else{memcpy(candidate.original_name,candidate.original.name,len);candidate.original.name=candidate.original_name;}
    }
    if(result==HENKA_SUCCESS)result=henka_video_open_mjpeg_avi(root,binding->video,&candidate.clip);
    henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    descriptor.generate_mipmaps=false;descriptor.vertical_flip=false;
    descriptor.min_filter=HENKA_TEXTURE_FILTER_LINEAR;
    if(result==HENKA_SUCCESS)result=henka_video_player_create(engine,candidate.clip,&descriptor,binding->looping,&candidate.player);
    henka_video_player_view view={0};
    if(result==HENKA_SUCCESS)result=henka_video_player_get_view(candidate.player,&view);
    if(result==HENKA_SUCCESS&&binding->audio[0])
    {
        if(!mixer)result=HENKA_ERROR_INVALID_ARGUMENT;
        if(result==HENKA_SUCCESS)result=henka_audio_stream_load_file(root,binding->audio,&candidate.stream);
        henka_audio_stream_info info={0};
        if(result==HENKA_SUCCESS)result=henka_audio_stream_get_info(candidate.stream,&info);
        uint64_t duration=0U;
        if(result==HENKA_SUCCESS&&(!frame_time(info.frame_count,info.sample_rate,&duration)||!duration))
            result=HENKA_ERROR_INVALID_ARGUMENT;
        if(result==HENKA_SUCCESS)
        {
            const uint64_t mismatch=duration>view.duration_us?duration-view.duration_us:view.duration_us-duration;
            if(mismatch>UINT64_C(1000000)/info.sample_rate+1U)result=HENKA_ERROR_INVALID_ARGUMENT;
        }
        if(result==HENKA_SUCCESS)
        {
            candidate.sample_rate=info.sample_rate;
            henka_audio_voice_desc desc=henka_audio_voice_desc_default();
            desc.looping=binding->looping;desc.spatial=true;desc.gain=0.65f;
            desc.min_distance=1.0f;desc.max_distance=8.0f;
            result=henka_audio_voice_play_stream(mixer,scene,entity,candidate.stream,&desc,&candidate.voice);
        }
        if(result==HENKA_SUCCESS)result=henka_audio_voice_pause(mixer,candidate.voice);
    }
    if(result==HENKA_SUCCESS)result=henka_video_player_set_playing(candidate.player,true);
    if(result==HENKA_SUCCESS)
    {
        henka_material display=candidate.original;
        display.type=HENKA_MATERIAL_TYPE_UNLIT;display.use_texture=true;display.use_lighting=false;
        display.base_color=(henka_vec4){1,1,1,1};display.base_color_texture=view.texture;
        display.cast_shadows=false;display.receive_shadows=false;
        display.emissive_texture=NULL;display.emissive_strength=0.0f;
        display.terrain_layers_enabled=false;
        result=henka_scene_set_entity_material(scene,entity,display);
    }
    if(result!=HENKA_SUCCESS)
    {
        retire_entry(&candidate);
        if(!runtime->count){henka_free(runtime->entries);runtime->entries=NULL;}
        return result;
    }
    runtime->entries[runtime->count++]=candidate;*out_on=true;return HENKA_SUCCESS;
}

henka_result sandbox3d_screen_update(sandbox3d_screen_runtime* runtime,double elapsed,bool diagnostics)
{
    if(!runtime||!isfinite(elapsed)||elapsed<0.0)return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<runtime->count;)
    {
        sandbox3d_screen_entry* e=&runtime->entries[i];
        if(!henka_scene_is_entity_valid(e->scene,e->entity))
        {
            const henka_result retired=restore_screen_at(runtime,i);
            if(retired!=HENKA_SUCCESS)return retired;
            continue;
        }
        henka_result result=HENKA_SUCCESS;henka_audio_voice_info audio={0};
        if(e->newly_started)
        {
            e->newly_started=false;
            if(e->voice)result=henka_audio_voice_resume(e->mixer,e->voice);
        }
        else if(e->stream)
        {
            result=henka_audio_voice_get_info(e->mixer,e->voice,&audio);
            if(result==HENKA_SUCCESS)
            {
                uint64_t time=0U;
                if(!frame_time(audio.source_frame,e->sample_rate,&time))return HENKA_ERROR_LIMIT;
                if(e->looping)
                {
                    henka_video_player_view view={0};
                    result=henka_video_player_get_view(e->player,&view);
                    if(result==HENKA_SUCCESS)time%=view.duration_us;
                }
                if(result==HENKA_SUCCESS)result=henka_video_player_seek_us(e->player,time);
            }
            else if(!e->looping)
            {
                henka_video_player_view end={0};
                result=henka_video_player_get_view(e->player,&end);
                if(result==HENKA_SUCCESS)result=henka_video_player_seek_us(e->player,end.duration_us);
                e->voice=HENKA_INVALID_AUDIO_VOICE_ID;
            }
        }
        else
        {
            const double us=elapsed*1000000.0+e->fractional_us;
            if(!isfinite(us)||us>=18446744073709551616.0)return HENKA_ERROR_LIMIT;
            const uint64_t whole=(uint64_t)us;
            e->fractional_us=us-(double)whole;
            result=henka_video_player_advance_us(e->player,whole);
        }
        if(result!=HENKA_SUCCESS)
        {
            fprintf(stderr,"Screen media stopped (%s). Restoring authored panel.\n",henka_result_to_string(result));
            const henka_result restored=restore_screen_at(runtime,i);
            if(restored!=HENKA_SUCCESS)return restored; /* retain borrowed texture until scene retirement */
            continue;
        }
        if(diagnostics)
        {
            henka_video_player_view view={0};
            result=henka_video_player_get_view(e->player,&view);
            if(result!=HENKA_SUCCESS)return result;
            if(view.frame!=e->last_reported_frame)
            {
                printf("HENKA_AUTOMATION_DIAGNOSTIC project_screen document_id=%llu frame=%u time_us=%llu audio_source_frame=%zu.\n",
                    (unsigned long long)e->id,view.frame,(unsigned long long)view.time_us,audio.source_frame);
                fflush(stdout);e->last_reported_frame=view.frame;
            }
        }
        ++i;
    }
    return HENKA_SUCCESS;
}
