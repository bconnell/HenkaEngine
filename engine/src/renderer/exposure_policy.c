#include "exposure_policy.h"
#include <math.h>
#include <float.h>
#include "../core/checked.h"

static bool manual_range(float value)
{ return isfinite(value)&&value>=-16.f&&value<=16.f; }

henka_exposure_policy henka_exposure_policy_default(void)
{
    return (henka_exposure_policy){.18f,-16.f,16.f,.7f,.25f};
}

bool henka_exposure_policy_is_valid(const henka_exposure_policy* policy)
{
    if(!policy||!isfinite(policy->key_luminance)||policy->key_luminance<FLT_MIN||
        policy->key_luminance>1.f||!manual_range(policy->minimum_stops)||
        !manual_range(policy->maximum_stops)||policy->minimum_stops>policy->maximum_stops||
        !isfinite(policy->brighten_half_life_seconds)||policy->brighten_half_life_seconds<FLT_MIN||
        !isfinite(policy->darken_half_life_seconds)||policy->darken_half_life_seconds<FLT_MIN)
        return false;
    const float floor=(float)((double)policy->key_luminance*exp2(-(double)policy->maximum_stops));
    return isfinite(floor)&&floor>=FLT_MIN;
}

bool henka_exposure_meter_requirements(int width,int height,henka_exposure_meter_layout* out)
{
    if(!out)return false;
    *out=(henka_exposure_meter_layout){0};
    if(width<=0||height<=0)return false;
    henka_exposure_meter_layout layout={0};
    do
    {
        width=henka_exposure_meter_next_extent(width);
        height=henka_exposure_meter_next_extent(height);
        size_t texels;
        if(!henka_checked_size_multiply((size_t)width,(size_t)height,&texels)||
            !henka_checked_size_add(layout.texels,texels,&layout.texels)||
            !henka_checked_size_add(layout.levels,1U,&layout.levels))return false;
    } while(width>1||height>1);
    size_t total_texels;
    if(!henka_checked_size_add(layout.texels,2U,&total_texels)||
        !henka_checked_size_multiply(total_texels,4U,&layout.texture_bytes))return false;
    *out=layout;return true;
}

bool henka_exposure_meter_floor(const henka_exposure_policy* policy,float* out)
{
    if(!out||!henka_exposure_policy_is_valid(policy))return false;
    *out=(float)((double)policy->key_luminance*exp2(-(double)policy->maximum_stops));
    return true;
}

bool henka_exposure_log_luminance(const henka_exposure_policy* policy,
    float red,float green,float blue,float* out)
{
    float floor;
    if(!out||!isfinite(red)||!isfinite(green)||!isfinite(blue)||
        !henka_exposure_meter_floor(policy,&floor))return false;
    const double luminance=.2126*fmax(0.0,red)+.7152*fmax(0.0,green)+.0722*fmax(0.0,blue);
    const double value=log2(fmax(luminance,(double)floor));
    if(!isfinite(value))return false;
    *out=(float)value;return true;
}

bool henka_exposure_target_stops(const henka_exposure_policy* policy,float mean_log_luminance,float* out)
{
    if(!out||!isfinite(mean_log_luminance)||!henka_exposure_policy_is_valid(policy))return false;
    const double desired=log2((double)policy->key_luminance)-(double)mean_log_luminance;
    *out=(float)fmin((double)policy->maximum_stops,fmax((double)policy->minimum_stops,desired));
    return true;
}

bool henka_exposure_adapt(const henka_exposure_policy* policy,float previous_stops,
    float mean_log_luminance,float elapsed_seconds,float* out)
{
    float target;
    if(!out||!isfinite(elapsed_seconds)||elapsed_seconds<0.f||
        !henka_exposure_target_stops(policy,mean_log_luminance,&target)||
        !isfinite(previous_stops)||previous_stops<policy->minimum_stops||previous_stops>policy->maximum_stops)
        return false;
    if(elapsed_seconds==0.f||previous_stops==target){*out=previous_stops;return true;}
    const double half=target>previous_stops?policy->brighten_half_life_seconds:policy->darken_half_life_seconds;
    const double alpha=-expm1(-log(2.0)*(double)elapsed_seconds/half);
    const double value=(double)previous_stops+((double)target-previous_stops)*alpha;
    *out=(float)fmin((double)policy->maximum_stops,fmax((double)policy->minimum_stops,value));
    return true;
}

bool henka_exposure_compose_manual(bool enabled,float manual_stops,float adapted_stops,float* out)
{
    if(!out||!manual_range(manual_stops)||(enabled&&!manual_range(adapted_stops)))return false;
    *out=enabled?fminf(16.f,fmaxf(-16.f,manual_stops+adapted_stops)):manual_stops;
    return true;
}
