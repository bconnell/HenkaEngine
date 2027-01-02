#include "editor_weather_precision.h"
#include <henka/memory.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if(!(x)) {fprintf(stderr,"weather precision failure %d: %s\n",__LINE__,#x);goto cleanup;} } while(0)
int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    henka_scene* scene=NULL;
    henka_scene* other=NULL;
    sandbox3d_weather_precision form={0};
    henka_scene_precipitation_desc weather={0},seen={0};
    int code=1;
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    CHECK(henka_scene_create(&other)==HENKA_SUCCESS);
    weather.rain=nextafterf(0.0f,1.0f);
    weather.snow=0.74382937f;
    weather.storm_strength=0.31415927f;
    weather.wind=(henka_vec2){-89.398765f,98.234567f};
    weather.rain_offset=(henka_vec3){nextafterf(256.f,0.f),125.123456f,0.001234567f};
    weather.snow_offset=(henka_vec3){2.1234567f,89.123456f,7.5555556f};
    weather.storm_phase=nextafterf(16.f,0.f);
    CHECK(henka_scene_set_precipitation(scene,weather)==HENKA_SUCCESS);
    const uint64_t baseline=henka_scene_get_render_revision(scene);
    CHECK(sandbox3d_weather_precision_begin(&form,scene)==HENKA_SUCCESS);
    CHECK(sandbox3d_weather_precision_apply(&form,scene)==HENKA_SUCCESS&&!form.open);
    CHECK(henka_scene_get_render_revision(scene)==baseline);
    CHECK(henka_scene_get_precipitation(scene,&seen)==HENKA_SUCCESS&&memcmp(&seen,&weather,sizeof(seen))==0);
    CHECK(sandbox3d_weather_precision_begin(&form,scene)==HENKA_SUCCESS);
    CHECK(sandbox3d_weather_precision_apply(&form,other)==HENKA_ERROR_INVALID_STATE&&form.open);
    (void)snprintf(form.text[0],sizeof(form.text[0]),"%s","0.127654321");
    (void)snprintf(form.text[5],sizeof(form.text[5]),"%s","256");
    CHECK(sandbox3d_weather_precision_apply(&form,scene)==HENKA_ERROR_INVALID_ARGUMENT&&form.open);
    CHECK(henka_scene_get_render_revision(scene)==baseline);
    (void)snprintf(form.text[5],sizeof(form.text[5]),"%s","34.1234567");
    (void)snprintf(form.text[11],sizeof(form.text[11]),"%s","nan");
    CHECK(sandbox3d_weather_precision_apply(&form,scene)==HENKA_ERROR_INVALID_ARGUMENT&&form.open);
    (void)snprintf(form.text[11],sizeof(form.text[11]),"%s","15.123456");
    memset(form.text[2],'1',sizeof(form.text[2]));
    CHECK(sandbox3d_weather_precision_apply(&form,scene)==HENKA_ERROR_INVALID_ARGUMENT&&form.open);
    (void)snprintf(form.text[2],sizeof(form.text[2]),"%s","0.456789123");
    CHECK(sandbox3d_weather_precision_apply(&form,scene)==HENKA_SUCCESS&&!form.open);
    CHECK(henka_scene_get_render_revision(scene)==baseline+1);
    CHECK(henka_scene_get_precipitation(scene,&seen)==HENKA_SUCCESS);
    CHECK(seen.rain==0.127654321f&&seen.rain_offset.x==34.1234567f&&seen.storm_phase==15.123456f&&seen.storm_strength==0.456789123f);
    CHECK(seen.snow==weather.snow&&seen.wind.x==weather.wind.x&&seen.snow_offset.z==weather.snow_offset.z);
    CHECK(sandbox3d_weather_precision_begin(&form,scene)==HENKA_SUCCESS);
    seen.snow=0.25f;
    CHECK(henka_scene_set_precipitation(scene,seen)==HENKA_SUCCESS);
    CHECK(sandbox3d_weather_precision_apply(&form,scene)==HENKA_ERROR_INVALID_STATE&&form.open);
    sandbox3d_weather_precision_cancel(&form);
    CHECK(!form.open&&!form.owner&&henka_scene_get_render_revision(scene)==baseline+2);
    code=0;
cleanup:
    henka_scene_destroy(other);
    henka_scene_destroy(scene);
    if(henka_memory_get_allocation_count()!=before) return 1;
    if(!code) puts("native weather precision exact roundtrip, validation, stale rejection and ownership PASS");
    return code;
}
