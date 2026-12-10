#include <henka/scene.h>
#include "../engine/src/scene/scene_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"weather track line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_scene_weather_key keys[HENKA_SCENE_MAX_WEATHER_KEYS];
static bool near(float a,float b) { return fabsf(a-b)<0.00001f; }
int main(void)
{
    henka_scene* scene=NULL;
    henka_scene_weather_state sample={0},saved,current;
    henka_scene_environment_desc environment=henka_scene_environment_default(),after;
    uint64_t revision,content;
    int result=1;
    keys[0].state.clouds=henka_scene_cloud_default();
    keys[0].state.clouds.enabled=true;
    keys[0].state.clouds.offset=(henka_vec2){254,2};
    keys[0].state.clouds.density=2;
    keys[0].state.precipitation.rain_offset=(henka_vec3){254,2,254};
    keys[0].state.precipitation.storm_phase=15;
    keys[0].curve=HENKA_SCENE_WEATHER_LINEAR;
    keys[1]=keys[0]; keys[1].tick=100;
    keys[1].state.clouds.offset=(henka_vec2){2,254};
    keys[1].state.clouds.density=6;
    keys[1].state.precipitation.rain_offset=(henka_vec3){2,254,2};
    keys[1].state.precipitation.rain=1;
    keys[1].state.precipitation.snow=0.5f;
    keys[1].state.precipitation.storm_strength=1;
    keys[1].state.precipitation.storm_phase=1;
    keys[1].state.aerial_perspective_density=0.04f;
    keys[1].curve=HENKA_SCENE_WEATHER_SMOOTH;
    OK(henka_scene_weather_sample(keys,2,200,50,&sample));
    CHECK(near(sample.clouds.density,4) && near(sample.clouds.offset.x,0) && near(sample.clouds.offset.y,0));
    CHECK(near(sample.precipitation.rain,0.5f) && near(sample.precipitation.snow,0.25f) &&
        near(sample.precipitation.storm_phase,0) && near(sample.precipitation.rain_offset.z,0) &&
        near(sample.aerial_perspective_density,0.02f));
    OK(henka_scene_weather_sample(keys,2,200,125,&sample));
    CHECK(near(sample.precipitation.rain,0.84375f));
    OK(henka_scene_weather_sample(keys,2,200,200,&sample));
    CHECK(sample.clouds.offset.x==254 && sample.precipitation.rain==0);
    OK(henka_scene_weather_sample(keys,2,0,UINT64_MAX,&sample));
    CHECK(sample.precipitation.rain==1);
    OK(henka_scene_weather_sample(keys,2,200,UINT64_MAX,&sample));
    OK(henka_scene_weather_sample(keys,2,200,UINT64_MAX%200U,&current));
    CHECK(sample.precipitation.rain==current.precipitation.rain);
    keys[0].curve=HENKA_SCENE_WEATHER_HOLD;
    OK(henka_scene_weather_sample(keys,2,0,99,&sample)); CHECK(sample.precipitation.rain==0);
    OK(henka_scene_weather_sample(keys,2,0,100,&sample)); CHECK(sample.precipitation.rain==1);
    keys[0].curve=HENKA_SCENE_WEATHER_LINEAR;
    keys[0].state.clouds=(henka_scene_cloud_desc){0};
    OK(henka_scene_weather_sample(keys,2,0,50,&sample));
    CHECK(sample.clouds.enabled && near(sample.clouds.density,3) &&
        sample.clouds.horizontal_scale==keys[1].state.clouds.horizontal_scale);
    saved=sample;
    keys[1].state.precipitation.rain=NAN;
    CHECK(henka_scene_weather_sample(keys,2,0,0,&sample)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved,&sample,sizeof(sample))==0);
    keys[1].state.precipitation.rain=1;
    CHECK(henka_scene_weather_sample(keys,2,100,0,&sample)==HENKA_ERROR_INVALID_ARGUMENT);
    keys[1].tick=0;
    CHECK(henka_scene_weather_sample(keys,2,0,0,&sample)==HENKA_ERROR_INVALID_ARGUMENT);
    keys[1].tick=100;
    OK(henka_scene_create(&scene));
    environment.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    environment.time_of_day_hours=17.25f;
    OK(henka_scene_set_environment(scene,environment));
    revision=henka_scene_get_render_revision(scene); content=scene->content_revision;
    OK(henka_scene_apply_weather_track(scene,keys,2,200,50));
    CHECK(henka_scene_get_render_revision(scene)==revision+1U && scene->content_revision==content+1U);
    OK(henka_scene_get_environment(scene,&after));
    CHECK(after.time_of_day_hours==17.25f && after.sun.intensity==environment.sun.intensity);
    OK(henka_scene_get_weather(scene,&current));
    CHECK(near(current.clouds.density,3) && near(current.precipitation.rain,0.5f));
    OK(henka_scene_apply_weather_track(scene,keys,2,200,50));
    CHECK(henka_scene_get_render_revision(scene)==revision+1U);
    scene->content_revision=UINT64_MAX;
    CHECK(henka_scene_apply_weather_track(scene,keys,2,200,100)==HENKA_ERROR_LIMIT);
    OK(henka_scene_get_weather(scene,&sample));
    CHECK(sample.clouds.density==current.clouds.density && sample.precipitation.rain==current.precipitation.rain);
    scene->content_revision=content+1U;
    environment.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
    OK(henka_scene_set_environment(scene,environment));
    CHECK(henka_scene_apply_weather_track(scene,keys,2,0,100)==HENKA_ERROR_INVALID_STATE);
    /* All 256 key positions and adjacent intervals are bounded and seekable. */
    for (size_t i=0U;i<HENKA_SCENE_MAX_WEATHER_KEYS;++i)
    {
        keys[i]=(henka_scene_weather_key){0};
        keys[i].tick=(uint64_t)i*4U;
        keys[i].curve=HENKA_SCENE_WEATHER_LINEAR;
        keys[i].state.precipitation.rain=(float)i/255.0f;
    }
    for (size_t i=0U;i<HENKA_SCENE_MAX_WEATHER_KEYS;++i)
    {
        OK(henka_scene_weather_sample(keys,HENKA_SCENE_MAX_WEATHER_KEYS,0,(uint64_t)i*4U,&sample));
        CHECK(sample.precipitation.rain==keys[i].state.precipitation.rain);
        if (i+1U<HENKA_SCENE_MAX_WEATHER_KEYS)
        {
            OK(henka_scene_weather_sample(keys,HENKA_SCENE_MAX_WEATHER_KEYS,0,(uint64_t)i*4U+2U,&sample));
            CHECK(near(sample.precipitation.rain,((float)i+0.5f)/255.0f));
        }
    }
    result=0;
cleanup:
    if (scene) henka_scene_destroy(scene);
    return result;
}
