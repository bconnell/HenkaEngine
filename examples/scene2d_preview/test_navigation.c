#include "preview_navigation.h"
#include <stdint.h>
#include <stdio.h>

#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)

static uint32_t random_next(uint32_t* state)
{
    *state=*state*UINT32_C(1664525)+UINT32_C(1013904223);
    return *state;
}

int main(void)
{
    preview_pointer p={91.0f,92.0f};
    CHECK(preview_scale_pointer(320.0f,240.0f,640,480,1280,960,true,&p));
    CHECK(p.x==640.0f && p.y==480.0f);
    CHECK(preview_scale_pointer(-5.0f,10.0f,100,100,200,300,false,&p));
    CHECK(p.x==-10.0f && p.y==30.0f);
    CHECK(!preview_scale_pointer(-1.0f,0.0f,100,100,200,300,true,&p));
    CHECK(!preview_scale_pointer(100.0f,0.0f,100,100,200,300,true,&p));
    CHECK(!preview_scale_pointer(-FLT_TRUE_MIN,0.0f,16384,16384,1,1,true,&p));
    CHECK(!preview_scale_pointer(0.0f,-FLT_TRUE_MIN,16384,16384,1,1,true,&p));
    CHECK(!preview_scale_pointer(0.0f,100.0f,100,100,200,300,true,&p));
    CHECK(!preview_scale_pointer(NAN,0.0f,100,100,200,300,false,&p));
    CHECK(!preview_scale_pointer(0.0f,INFINITY,100,100,200,300,false,&p));
    CHECK(!preview_scale_pointer(0.0f,0.0f,0,100,200,300,false,&p));
    CHECK(!preview_scale_pointer(0.0f,0.0f,100,100,16385,300,false,&p));
    volatile float maximum_float=FLT_MAX;
    bool (*volatile scale_pointer_fn)(float,float,int,int,int,int,bool,preview_pointer*)=
        preview_scale_pointer;
    CHECK(!scale_pointer_fn(maximum_float,0.0f,1,100,200,300,false,&p));
    CHECK(p.x==-10.0f && p.y==30.0f);
    CHECK(!preview_scale_pointer(0.0f,0.0f,1,1,1,1,false,NULL));
    uint32_t seed=UINT32_C(192837);
    for (unsigned i=0;i<100000U;++i)
    {
        const int ww=(int)(random_next(&seed)%8192U)+1,wh=(int)(random_next(&seed)%8192U)+1;
        const int fw=(int)(random_next(&seed)%16384U)+1,fh=(int)(random_next(&seed)%16384U)+1;
        const float x=(float)(random_next(&seed)%(uint32_t)ww),y=(float)(random_next(&seed)%(uint32_t)wh);
        CHECK(preview_scale_pointer(x,y,ww,wh,fw,fh,true,&p));
        CHECK(fabs((double)p.x-(double)x/ww*fw)<0.001);
        CHECK(fabs((double)p.y-(double)y/wh*fh)<0.001);
        CHECK(preview_scale_pointer(-x,-y,ww,wh,fw,fh,false,&p));
        CHECK(p.x<=0.0f && p.y<=0.0f);
    }
    float factor=91.0f;
    CHECK(!preview_wheel_factor(NAN,&factor) && factor==91.0f);
    CHECK(!preview_wheel_factor(INFINITY,&factor) && factor==91.0f);
    /* Keep the null-output negative case out of MSVC Release constant folding. */
    bool (*volatile wheel_factor_fn)(float,float*)=preview_wheel_factor;
    volatile float wheel_without_output=1.0f;
    CHECK(!wheel_factor_fn(wheel_without_output,NULL));
    CHECK(preview_wheel_factor(0.0f,&factor) && factor==1.0f);
    CHECK(preview_wheel_factor(1.0f,&factor) && factor==1.25f);
    CHECK(preview_wheel_factor(-1.0f,&factor) && fabsf(factor-0.8f)<0.00001f);
    CHECK(preview_wheel_factor(FLT_MAX,&factor) && factor==powf(1.25f,8.0f));
    CHECK(preview_wheel_factor(-FLT_MAX,&factor) && factor==powf(1.25f,-8.0f));
    CHECK(preview_wheel_factor(0.5f,&factor) && factor>1.0f && factor<1.25f);
    puts("Preview navigation: 100000 pointer scales, DPI, bounds, rejection and wheel increments passed");
    return 0;
}
