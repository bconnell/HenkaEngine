#include "editor_weather_precision.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fields(henka_scene_precipitation_desc* value,
    float* out[SANDBOX3D_WEATHER_PRECISION_FIELDS])
{
    out[0]=&value->rain;
    out[1]=&value->snow;
    out[2]=&value->storm_strength;
    out[3]=&value->wind.x;
    out[4]=&value->wind.y;
    out[5]=&value->rain_offset.x;
    out[6]=&value->rain_offset.y;
    out[7]=&value->rain_offset.z;
    out[8]=&value->snow_offset.x;
    out[9]=&value->snow_offset.y;
    out[10]=&value->snow_offset.z;
    out[11]=&value->storm_phase;
}

const char* sandbox3d_weather_precision_label(size_t field)
{
    static const char* const labels[]={
        "Rain [0,1]", "Snow [0,1]", "Storm [0,1]", "Wind X", "Wind Z",
        "Rain offset X", "Rain offset Y", "Rain offset Z",
        "Snow offset X", "Snow offset Y", "Snow offset Z", "Storm phase"
    };
    return field<SANDBOX3D_WEATHER_PRECISION_FIELDS?labels[field]:NULL;
}

static bool parse_field(const char* text,float* out)
{
    char* end=NULL;
    if(!memchr(text,'\0',SANDBOX3D_WEATHER_PRECISION_TEXT)) return false;
    errno=0;
    const float value=strtof(text,&end);
    /* Correctly rounded representable subnormal values can raise ERANGE.
     * Reject underflow to zero and overflow, not legal finite binary32. */
    if(end==text||*end!='\0'||!isfinite(value)||
        (errno!=0 && !(errno==ERANGE&&fpclassify(value)==FP_SUBNORMAL)))
        return false;
    *out=value;
    return true;
}

henka_result sandbox3d_weather_precision_begin(sandbox3d_weather_precision* draft,
    const henka_scene* scene)
{
    sandbox3d_weather_precision candidate={0};
    float* values[SANDBOX3D_WEATHER_PRECISION_FIELDS];
    if(!draft||!scene) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=henka_scene_get_precipitation(scene,&candidate.original);
    if(result!=HENKA_SUCCESS) return result;
    fields(&candidate.original,values);
    for(size_t i=0;i<SANDBOX3D_WEATHER_PRECISION_FIELDS;++i)
    {
        const int n=snprintf(candidate.text[i],sizeof(candidate.text[i]),"%.*g",
            FLT_DECIMAL_DIG,(double)*values[i]);
        if(n<0||(size_t)n>=sizeof(candidate.text[i])) return HENKA_ERROR_NUMERIC_RANGE;
    }
    candidate.owner=scene;
    candidate.open=true;
    *draft=candidate;
    return HENKA_SUCCESS;
}

void sandbox3d_weather_precision_cancel(sandbox3d_weather_precision* draft)
{
    if(draft) memset(draft,0,sizeof(*draft));
}

henka_result sandbox3d_weather_precision_apply(sandbox3d_weather_precision* draft,
    henka_scene* scene)
{
    henka_scene_precipitation_desc current,candidate,original;
    float* current_fields[SANDBOX3D_WEATHER_PRECISION_FIELDS];
    float* original_fields[SANDBOX3D_WEATHER_PRECISION_FIELDS];
    float* candidate_fields[SANDBOX3D_WEATHER_PRECISION_FIELDS];
    if(!draft||!scene||!draft->open||draft->owner!=scene)
        return HENKA_ERROR_INVALID_STATE;
    henka_result result=henka_scene_get_precipitation(scene,&current);
    if(result!=HENKA_SUCCESS) return result;
    original=draft->original;
    candidate=current;
    fields(&current,current_fields);
    fields(&original,original_fields);
    fields(&candidate,candidate_fields);
    for(size_t i=0;i<SANDBOX3D_WEATHER_PRECISION_FIELDS;++i)
    {
        /* An intervening weather edit must not be overwritten by an older
         * form. Non-weather scene edits are intentionally independent. */
        if(*current_fields[i]!=*original_fields[i]) return HENKA_ERROR_INVALID_STATE;
        if(!parse_field(draft->text[i],candidate_fields[i])) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(!henka_scene_precipitation_is_valid(&candidate)) return HENKA_ERROR_INVALID_ARGUMENT;
    result=henka_scene_set_precipitation(scene,candidate);
    if(result==HENKA_SUCCESS) sandbox3d_weather_precision_cancel(draft);
    return result;
}
