#include "renderer/exposure_policy.h"
#include <math.h>
#include <float.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do{if(!(x)){fprintf(stderr,"Exposure policy %d: %s\n",__LINE__,#x);return 1;}}while(0)
static bool henka_test_float_close(float a,float b){return fabsf(a-b)<0.00002f;}

int main(void)
{
    const henka_exposure_policy policy=henka_exposure_policy_default();
    CHECK(henka_exposure_policy_is_valid(&policy));
    henka_exposure_meter_layout layout;
    CHECK(henka_exposure_meter_requirements(1,1,&layout)&&layout.levels==1U&&layout.texels==1U&&layout.texture_bytes==12U);
    CHECK(henka_exposure_meter_requirements(7,5,&layout)&&layout.levels==1U&&layout.texels==1U&&layout.texture_bytes==12U);
    CHECK(henka_exposure_meter_requirements(1,3,&layout)&&layout.levels==1U&&layout.texels==1U);
    CHECK(henka_exposure_meter_requirements(3840,2160,&layout));
    CHECK(layout.levels==6U&&layout.texels==552907U&&layout.texture_bytes==(layout.texels+2U)*4U);
    CHECK(!henka_exposure_meter_requirements(0,7,&layout)&&layout.levels==0U&&layout.texture_bytes==0U);
    float floor=0.f,log_lum=0.f,target=0.f;
    CHECK(henka_exposure_meter_floor(&policy,&floor)&&henka_test_float_close(floor,.18f/65536.f));
    CHECK(henka_exposure_log_luminance(&policy,0,0,0,&log_lum)&&henka_test_float_close(log_lum,log2f(floor)));
    CHECK(henka_exposure_target_stops(&policy,log_lum,&target)&&henka_test_float_close(target,16.f));
    CHECK(henka_exposure_log_luminance(&policy,policy.key_luminance,policy.key_luminance,policy.key_luminance,&log_lum));
    CHECK(henka_exposure_target_stops(&policy,log_lum,&target)&&henka_test_float_close(target,0.f));
    CHECK(henka_exposure_log_luminance(&policy,-2,.5f,0,&log_lum)&&henka_test_float_close(log_lum,log2f(.7152f*.5f)));
    const float dim=log2f(policy.key_luminance)-4.f,bright=log2f(policy.key_luminance)+4.f;
    float adapted=0.f;
    CHECK(henka_exposure_adapt(&policy,0,dim,.7f,&adapted)&&henka_test_float_close(adapted,2.f));
    CHECK(henka_exposure_adapt(&policy,adapted,dim,.7f,&adapted)&&henka_test_float_close(adapted,3.f));
    CHECK(henka_exposure_adapt(&policy,0,bright,.25f,&adapted)&&henka_test_float_close(adapted,-2.f));
    CHECK(henka_exposure_adapt(&policy,adapted,dim,.7f,&adapted)&&henka_test_float_close(adapted,1.f));
    CHECK(henka_exposure_adapt(&policy,adapted,dim,0.f,&adapted)&&henka_test_float_close(adapted,1.f));
    float partitioned=0.f;
    for(int i=0;i<7;++i)CHECK(henka_exposure_adapt(&policy,partitioned,dim,.1f,&partitioned));
    CHECK(henka_test_float_close(partitioned,2.f));
    CHECK(henka_exposure_adapt(&policy,partitioned,dim,FLT_MAX,&adapted)&&henka_test_float_close(adapted,4.f));
    CHECK(henka_exposure_adapt(&policy,0,log2f(policy.key_luminance)-100.f,.7f,&adapted)&&henka_test_float_close(adapted,8.f));
    const float manual=-0.f;
    CHECK(henka_exposure_compose_manual(false,manual,NAN,&adapted)&&memcmp(&manual,&adapted,sizeof(manual))==0);
    CHECK(henka_exposure_compose_manual(true,2.f,3.f,&adapted)&&adapted==5.f);
    CHECK(henka_exposure_compose_manual(true,12.f,10.f,&adapted)&&adapted==16.f);
    const float preserve=17.25f;
    adapted=preserve;
    CHECK(!henka_exposure_adapt(&policy,0,NAN,.1f,&adapted)&&adapted==preserve);
    CHECK(!henka_exposure_adapt(&policy,0,dim,-.1f,&adapted)&&adapted==preserve);
    CHECK(!henka_exposure_log_luminance(&policy,INFINITY,0,0,&adapted)&&adapted==preserve);
    CHECK(!henka_exposure_compose_manual(true,0,NAN,&adapted)&&adapted==preserve);
    henka_exposure_policy bad=policy;bad.maximum_stops=-17.f;
    CHECK(!henka_exposure_policy_is_valid(&bad));
    bad=policy;bad.brighten_half_life_seconds=0.f;CHECK(!henka_exposure_policy_is_valid(&bad));
    bad=policy;bad.key_luminance=FLT_MIN;CHECK(!henka_exposure_policy_is_valid(&bad));
    bad=policy;bad.minimum_stops=2.f;bad.maximum_stops=1.f;CHECK(!henka_exposure_policy_is_valid(&bad));
    printf("Exposure policy: exact extent/resource layout, finite meter floor, Rec.709, key target, asymmetric half-life and frame partition, manual bit-exact disabled, invalid input preservation.\n");
    return 0;
}
